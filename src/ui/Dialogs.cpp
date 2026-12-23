#include "Dialogs.h"
#include "BinaryData.h"

namespace loom
{
static void panelBack (Graphics& g, Component& c)
{
    g.setColour (theme::c().panel);
    g.fillRoundedRectangle (c.getLocalBounds().toFloat(), 6);
    g.setColour (theme::c().hover);
    g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (0.5f), 6, 1);
}

Modal::Modal (std::unique_ptr<Component> c, std::function<void()> d, bool t)
    : panel (std::move (c)), dismiss (std::move (d)), top (t)
{
    addAndMakeVisible (*panel);
    setWantsKeyboardFocus (true);
}

void Modal::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.5f));
}

void Modal::resized()
{
    const int w = jmin (panel->getWidth(), getWidth() - 24), h = jmin (panel->getHeight(), getHeight() - 24);
    panel->setBounds ((getWidth() - w) / 2, top ? jmin (90, (getHeight() - h) / 2) : (getHeight() - h) / 2, w, h);
}

bool Modal::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::escapeKey && dismiss)
    {
        dismiss();
        return true;
    }
    panel->keyPressed (k);
    return true;
}

//==============================================================================
CommandPalette::CommandPalette (std::vector<Command> c, std::function<void()> cl) : all (std::move (c)), close (std::move (cl))
{
    setSize (560, 430);
    search.setFont (theme::font (16));
    search.setIndents (14, 0);
    search.setJustification (Justification::centredLeft);
    search.setTextToShowWhenEmpty ("Type a command", theme::c().faint);
    search.onTextChange = [this] { filter(); };
    search.onReturnKey = [this] { choose (list.getSelectedRow()); };
    search.onEscapeKey = [this] { close(); };
    search.addKeyListener (this);
    list.setModel (this);
    list.setRowHeight (34);
    list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);
    list.setWantsKeyboardFocus (false);
    addAndMakeVisible (search);
    addAndMakeVisible (list);
    filter();
}

void CommandPalette::filter()
{
    shown.clear();
    const auto words = StringArray::fromTokens (search.getText(), " ", "");
    for (int i = 0; i < (int) all.size(); ++i)
    {
        bool ok = true;
        for (auto& w : words)
            ok &= (all[(size_t) i].name + " " + all[(size_t) i].hint).containsIgnoreCase (w);
        if (ok)
            shown.push_back (i);
    }
    const auto q = search.getText().trim();
    std::stable_sort (
        shown.begin(), shown.end(), [&] (int a, int b)
        { return all[(size_t) a].name.startsWithIgnoreCase (q) && ! all[(size_t) b].name.startsWithIgnoreCase (q); });
    list.updateContent();
    list.selectRow (0);
    list.repaint();
}

void CommandPalette::choose (int r)
{
    if (! isPositiveAndBelow (r, shown.size()))
        return;
    auto fn = all[(size_t) shown[(size_t) r]].run;
    auto c = close;
    MessageManager::callAsync (
        [fn, c]
        {
            c();
            fn();
        });
}

bool CommandPalette::keyPressed (const KeyPress& k, Component*)
{
    const int d = k == KeyPress::downKey ? 1 : k == KeyPress::upKey ? -1 : 0;
    if (d == 0)
        return false;
    list.selectRow (jlimit (0, jmax (0, getNumRows() - 1), list.getSelectedRow() + d));
    return true;
}

void CommandPalette::paintListBoxItem (int r, Graphics& g, int w, int h, bool sel)
{
    if (! isPositiveAndBelow (r, shown.size()))
        return;
    auto& t = theme::c();
    auto& c = all[(size_t) shown[(size_t) r]];
    Rectangle<int> a (0, 0, w, h);
    if (sel)
    {
        g.setColour (t.hover);
        g.fillRoundedRectangle (a.reduced (2, 1).toFloat(), 3);
    }
    a.reduce (14, 0);
    theme::text (g, shortcutText (c.key), a.removeFromRight (120), 12, 500, t.faint, Justification::centredRight);
    theme::text (g, c.name, a, 13.5f, 400, t.text);
}

void CommandPalette::paint (Graphics& g)
{
    panelBack (g, *this);
    if (shown.empty())
        theme::text (g, "No matching command", list.getBounds().removeFromTop (60), 13, 400, theme::c().faint,
                     Justification::centred);
}

void CommandPalette::resized()
{
    auto r = getLocalBounds().reduced (12);
    search.setBounds (r.removeFromTop (42));
    r.removeFromTop (8);
    list.setBounds (r);
}

//==============================================================================
MessagePanel::MessagePanel (String t, String b, std::vector<std::pair<String, std::function<void()>>> bs,
                            std::function<void()> close)
    : title (std::move (t)), body (std::move (b))
{
    for (size_t i = 0; i < bs.size(); ++i)
    {
        auto x = std::make_unique<Btn> (bs[i].first, i == 0 ? Btn::primary : Btn::filled);
        x->onClick = [fn = bs[i].second, close]
        {
            MessageManager::callAsync (
                [fn, close]
                {
                    close();
                    if (fn)
                        fn();
                });
        };
        addAndMakeVisible (*x);
        buttons.push_back (std::move (x));
    }
    const int lines = StringArray::fromLines (body).size() + body.length() / 64;
    setSize (460, 190 + jmax (0, lines - 3) * 17);
}

// Return takes the main button. Escape takes Cancel, or the only button there is.
bool MessagePanel::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::returnKey)
        buttons.front()->triggerClick();
    else if (k == KeyPress::escapeKey)
        for (auto& b : buttons)
            if (b->getButtonText() == "Cancel" || buttons.size() == 1)
                b->triggerClick();
    return true;
}

void MessagePanel::paint (Graphics& g)
{
    panelBack (g, *this);
    auto r = getLocalBounds().reduced (24, 20);
    theme::text (g, title, r.removeFromTop (24), 16, 600, theme::c().text);
    r.removeFromTop (8);
    g.setColour (theme::c().dim);
    g.setFont (theme::font (13));
    g.drawFittedText (body, r.withTrimmedBottom (44), Justification::topLeft, 20, 1.0f);
}

void MessagePanel::resized()
{
    auto r = getLocalBounds().reduced (24, 20).removeFromBottom (32);
    for (auto& b : buttons)
    {
        b->setBounds (r.removeFromRight (jmax (84, b->idealWidth())));
        r.removeFromRight (8);
    }
}

//==============================================================================
static constexpr int labelW = 150;

static ParamDef toggleDef (const char* n)
{
    return { n, "", "", 0, 1, 0, 0, Unit::toggle };
}

ExportPanel::ExportPanel (Session& x, std::function<void()> c) : Thread ("Loom export"), s (x), close (std::move (c))
{
    setSize (520, 512);
    auto& p = s.project();
    range.setItems ({ "Whole song", "Loop region", "Pattern" });
    format.setItems ({ "WAV", "FLAC", "MP3" });
    format.tips = { "Uncompressed, for mastering and other programs", "Smaller, without any loss", "320 kbit/s, for sharing" };
    format.select (jlimit (0, 2, s.settings().getIntValue ("exportFormat", 0)));
    format.onSelect = [this] (int i)
    {
        s.settings().setValue ("exportFormat", i);
        update();
    };
    depth.onSelect = [this] (int i) { bits = i == 0 ? 16 : i == 1 ? 24 : 32; };
    settings.sampleRate = s.settings().getDoubleValue ("exportRate", 48000);
    settings.patternId = s.patternId;
    range.select (p.songEnd() == 0 ? 2 : s.engine.mode() == Engine::Mode::song ? 0 : 2);
    range.onSelect = [this] (int) { update(); };
    rate.onOpen = [this]
    {
        PopupMenu m;
        for (int r : { 44100, 48000, 88200, 96000, 192000 })
            m.addItem (String (r / 1000.0, r % 1000 ? 1 : 0) + " kHz", true, r == (int) settings.sampleRate,
                       [this, r]
                       {
                           settings.sampleRate = r;
                           s.settings().setValue ("exportRate", r);
                           update();
                       });
        showMenu (m, rate);
    };
    tail.onOpen = [this]
    {
        PopupMenu m;
        const char* n[] = { "Let reverb and delay ring out", "Cut exactly at the end", "Seamless loop" };
        for (int i = 0; i < 3; ++i)
            m.addItem (n[i], true, (int) settings.tail == i,
                       [this, i]
                       {
                           settings.tail = (RenderSettings::Tail) i;
                           update();
                       });
        showMenu (m, tail);
    };
    normalise.bind (toggleDef ("n"), [this] { return norm; }, [this] (float v, int) { norm = v; }, {});
    dither.bind (toggleDef ("d"), [this] { return dith; }, [this] (float v, int) { dith = v; }, {});
    stems.bind (toggleDef ("s"), [this] { return stem; }, [this] (float v, int) { stem = v; }, {});
    go.onClick = [this] { begin(); };
    cancel.onClick = [this]
    {
        if (isThreadRunning())
        {
            signalThreadShouldExit();
            return;
        }
        auto cl = close;
        MessageManager::callAsync ([cl] { cl(); });
    };
    reveal.onClick = [this] { target.revealToUser(); };
    for (auto* q : std::initializer_list<Component*> { &range, &format, &depth, &rate, &tail, &normalise, &dither, &stems, &go, &cancel })
        addAndMakeVisible (q);
    addChildComponent (reveal);
    update();
}

ExportPanel::~ExportPanel()
{
    stopThread (10000);
}

void ExportPanel::update()
{
    const char* n[] = { "Let reverb and delay ring out", "Cut exactly at the end", "Seamless loop" };
    tail.setText (n[(int) settings.tail]);
    rate.setText (String (settings.sampleRate / 1000, std::fmod (settings.sampleRate, 1000) > 1 ? 1 : 0) + " kHz");
    const int kind = format.selected();
    if (kind == 0)
        depth.setItems ({ "16-bit", "24-bit", "32-bit float" });
    else
    {
        depth.setItems (kind == 1 ? StringArray { "16-bit", "24-bit" } : StringArray { "320 kbit/s" });
        bits = jmin (bits, 24);
    }
    depth.select (kind == 2 ? 0 : bits == 16 ? 0 : bits == 24 ? 1 : 2);
    if (kind == 2 && settings.sampleRate > 48000) // the most MP3 can hold
        rate.setText ("48 kHz");
    rate.setEnabled (kind != 2 || settings.sampleRate <= 48000);
    dither.setEnabled (kind != 2);
    dither.setAlpha (kind != 2 ? 1.0f : 0.4f);
    auto& p = s.project();
    go.setEnabled (range.selected() == 2 || (range.selected() == 1 ? p.loopEnd > p.loopStart : p.songEnd() > 0));
    repaint();
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (24, 20);
    r.removeFromTop (40);
    auto row = [&] (Component& c, int w = 0)
    {
        auto q = r.removeFromTop (32);
        q.removeFromLeft (labelW);
        c.setBounds (w > 0 ? q.removeFromLeft (w) : q);
        r.removeFromTop (10);
    };
    row (range);
    row (format, 220);
    row (rate, 140);
    row (depth);
    row (tail);
    row (normalise, 40);
    row (dither, 40);
    row (stems, 40);
    auto b = getLocalBounds().reduced (24, 20).removeFromBottom (34);
    go.setBounds (b.removeFromRight (100));
    b.removeFromRight (8);
    cancel.setBounds (b.removeFromRight (90));
    reveal.setBounds (b.removeFromLeft (130));
}

void ExportPanel::paint (Graphics& g)
{
    panelBack (g, *this);
    auto& t = theme::c();
    auto r = getLocalBounds().reduced (24, 20);
    theme::text (g, "Export audio", r.removeFromTop (28), 17, 600, t.text);
    const char* l[] = { "Range", "Format", "Sample rate", "Quality", "Ending", "Normalize to -0.3 dB", "Dither", "Separate track stems" };
    int y = range.getY();
    for (auto* n : l)
    {
        theme::text (g, n, { 24, y, labelW, 32 }, 13, 400, t.dim);
        y += 42;
    }
    auto st = getLocalBounds().reduced (24, 0).withTop (getHeight() - 104).withHeight (40);
    String msg;
    Colour col = t.dim;
    if (progress >= 0 && ! finished)
    {
        auto bar = st.toFloat().withSizeKeepingCentre ((float) st.getWidth(), 6);
        g.setColour (t.raised);
        g.fillRoundedRectangle (bar, 3);
        g.setColour (t.accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) progress.load()), 3);
        return;
    }
    if (finished)
    {
        if (result.status.failed())
        {
            msg = result.status.getErrorMessage();
            col = t.warn;
        }
        else
            msg = "Saved " + target.getFileName()
                  + (result.files.size() > 1 ? " and " + String (result.files.size() - 1) + " stems" : "") + ". "
                  + String (result.lufs, 1) + " LUFS, true peak " + String (result.truePeakDb, 1) + " dB."
                  + (result.missingPlugins.isEmpty() ? String() : " Without " + result.missingPlugins.joinIntoString (", ") + ", which could not be loaded.");
        if (result.missingPlugins.size() > 0)
            col = t.warn;
    }
    else if (! go.isEnabled())
        msg = range.selected() == 1 ? "Drag across the ruler in Arrange to set a loop region first."
                                    : "The arrangement is empty. Choose Pattern, or add clips in Arrange.";
    g.setColour (col);
    g.setFont (theme::font (12.5f));
    g.drawFittedText (msg, st, Justification::centredLeft, 2, 1.0f);
}

void ExportPanel::begin()
{
    if (isThreadRunning())
        return;
    auto dir =
        s.doc.file().existsAsFile()
            ? s.doc.file().getParentDirectory()
            : File (s.settings().getValue ("exportDir", File::getSpecialLocation (File::userMusicDirectory).getFullPathName()));
    const auto name = range.selected() == 2 ? s.pattern()->name : s.project().name;
    settings.format = (RenderSettings::Format) format.selected();
    const String ext = extensionFor (settings.format);
    chooser = std::make_unique<FileChooser> ("Export audio", dir.getChildFile (File::createLegalFileName (name) + "." + ext), "*." + ext);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f == File())
                                  return;
                              target = f.withFileExtension (extensionFor (settings.format));
                              s.settings().setValue ("exportDir", target.getParentDirectory().getFullPathName());
                              settings.range = (RenderSettings::Range) range.selected();
                              settings.bits = bits;
                              settings.normalise = norm > 0.5f;
                              settings.dither = dith > 0.5f;
                              settings.stems = stem > 0.5f;
                              copy = s.snapshot();
                              finished = false;
                              progress = 0;
                              reveal.setVisible (false);
                              go.setEnabled (false);
                              startThread();
                              startTimerHz (30);
                          });
}

void ExportPanel::run()
{
    auto use = settings;
    if (use.format == RenderSettings::Format::mp3)
        use.sampleRate = jmin (use.sampleRate, 48000.0);
    auto r = renderToFile (copy, s.pool, target, use,
                          [this] (double p)
                          {
                              progress = p;
                              return ! threadShouldExit();
                          });
    if (threadShouldExit())
        r.status = Result::fail ("Export cancelled.");
    result = r;
}

void ExportPanel::timerCallback()
{
    if (! isThreadRunning())
    {
        stopTimer();
        finished = true;
        progress = -1;
        go.setEnabled (true);
        cancel.setButtonText (result.status.wasOk() ? "Close" : "Cancel");
        reveal.setVisible (result.status.wasOk());
    }
    repaint();
}

//==============================================================================
PluginsPanel::PluginsPanel (Session& x, std::function<void()> close) : s (x)
{
    list.setModel (this);
    list.setRowHeight (32);
    list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);
    list.setWantsKeyboardFocus (false);
    folders.setText ("Folders");
    folders.onOpen = [this] { folderMenu(); };
    scan.onClick = [this]
    {
        if (s.plugins->scanning())
            s.plugins->stopScan();
        else
            s.plugins->scan (false);
        refresh();
    };
    unblock.onClick = [this]
    {
        s.plugins->unblock();
        s.refreshEngine();
        refresh();
        resized();
    };
    done.onClick = [close] { MessageManager::callAsync ([close] { close(); }); };
    for (auto* c : std::initializer_list<Component*> { &list, &folders, &scan, &done })
        addAndMakeVisible (c);
    addChildComponent (unblock);
    setSize (560, 560);
    refresh();
    startTimerHz (10);
}

void PluginsPanel::refresh()
{
    rows.clear();
    found = 0;
    for (bool inst : { true, false })
        for (auto& d : s.plugins->plugins (inst))
        {
            rows.push_back ({ d.name, d.manufacturerName + (inst ? "  Instrument" : "  Effect"), false });
            ++found;
        }
    if (! s.plugins->scanning())
        for (auto& f : s.plugins->failed())
            rows.push_back ({ File::createFileWithoutCheckingPath (f).getFileNameWithoutExtension(), "Did not load", true });
    scan.setButtonText (s.plugins->scanning() ? "Stop" : "Look for new plugins");
    unblock.setVisible (! s.plugins->blockedFiles().isEmpty());
    list.updateContent();
    list.repaint();
    repaint();
}

void PluginsPanel::timerCallback()
{
    const bool now = s.plugins->scanning();
    if (now || wasScanning)
        refresh();
    wasScanning = now;
}

void PluginsPanel::folderMenu()
{
    PopupMenu m;
    auto store = [this]
    {
        s.settings().setValue ("pluginFolders", s.plugins->extraFolders.joinIntoString ("\n"));
        s.plugins->scan (false);
        refresh();
    };
    m.addSectionHeader ("Plugins are looked for in");
    for (auto& f : s.plugins->folders())
    {
        if (s.plugins->extraFolders.contains (f))
        {
            PopupMenu sub;
            sub.addItem ("Remove from the list",
                         [this, f, store]
                         {
                             s.plugins->extraFolders.removeString (f);
                             store();
                         });
            m.addSubMenu (f, sub);
        }
        else
            m.addItem (f, false, false, [] {});
    }
    m.addSeparator();
    m.addItem ("Add folder...", ! s.plugins->scanning(), false,
               [this, store]
               {
                   chooser = std::make_unique<FileChooser> ("Choose a folder of VST3 plugins");
                   chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                                         [this, store] (const FileChooser& c)
                                         {
                                             if (! c.getResult().isDirectory())
                                                 return;
                                             s.plugins->extraFolders.addIfNotAlreadyThere (c.getResult().getFullPathName());
                                             store();
                                         });
               });
    m.addItem ("Check every plugin again", ! s.plugins->scanning(), false,
               [this]
               {
                   s.plugins->scan (true);
                   refresh();
               });
    m.addItem ("Look for new plugins when Loom starts", true, s.settings().getBoolValue ("scanAtStart", true),
               [this] { s.settings().setValue ("scanAtStart", ! s.settings().getBoolValue ("scanAtStart", true)); });
    showMenu (m, folders);
}

void PluginsPanel::paintListBoxItem (int r, Graphics& g, int w, int h, bool)
{
    if (! isPositiveAndBelow (r, rows.size()))
        return;
    auto& t = theme::c();
    auto& x = rows[(size_t) r];
    Rectangle<int> a (0, 0, w, h);
    g.setColour (t.line);
    g.fillRect (a.removeFromBottom (1));
    a.reduce (4, 0);
    theme::text (g, x.detail, a.removeFromRight (230), 12, 400, x.failed ? t.warn : t.faint, Justification::centredRight);
    theme::text (g, x.name, a, 13, 500, x.failed ? t.dim : t.text);
}

void PluginsPanel::paint (Graphics& g)
{
    panelBack (g, *this);
    auto& t = theme::c();
    theme::text (g, "VST3 plugins", { 24, 18, 300, 28 }, 17, 600, t.text);
    const auto line = Rectangle<int> (24, 50, getWidth() - 48, 24);
    auto& h = *s.plugins;
    if (h.scanning())
    {
        const int total = h.scanTotal, at = h.scanned;
        theme::text (g, total == 0 ? String ("Looking...") : "Checking " + String (jmin (total, at + 1)) + " of " + String (total), line, 13, 400, t.dim);
        if (total > 0)
        {
            const auto bar = line.toFloat().withTrimmedLeft (150).withSizeKeepingCentre ((float) line.getWidth() - 150, 4);
            g.setColour (t.raised);
            g.fillRoundedRectangle (bar, 2);
            g.setColour (t.accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) at / (float) total), 2);
        }
    }
    else
        theme::text (g,
                     unblock.isVisible() ? File::createFileWithoutCheckingPath (h.blockedFiles()[0]).getFileNameWithoutExtension() + " is switched off because it crashed."
                     : found == 0        ? String ("None found yet. Loom hosts 64-bit VST3 plugins.")
                                         : String (found) + (found == 1 ? " plugin ready to use" : " plugins ready to use"),
                     line.withTrimmedRight (unblock.isVisible() ? 120 : 0), 13, 400, unblock.isVisible() ? t.warn : t.dim);
}

void PluginsPanel::resized()
{
    auto r = getLocalBounds().reduced (24, 20);
    auto b = r.removeFromBottom (34);
    done.setBounds (b.removeFromRight (90));
    folders.setBounds (b.removeFromLeft (110));
    b.removeFromLeft (8);
    scan.setBounds (b.removeFromLeft (190));
    r.removeFromTop (60);
    r.removeFromBottom (14);
    unblock.setBounds (getWidth() - 24 - 110, 48, 110, 28);
    list.setBounds (r);
}

//==============================================================================
SettingsPanel::SettingsPanel (Session& x, std::function<void()> close, std::function<void()> ap)
    : s (x), appearance (std::move (ap))
{
    auto& dm = s.devices;
    driver.onOpen = [this, &dm]
    {
        PopupMenu m;
        for (auto* t : dm.getAvailableDeviceTypes())
            m.addItem (t->getTypeName(), true, t->getTypeName() == dm.getCurrentAudioDeviceType(),
                       [this, &dm, n = t->getTypeName()]
                       {
                           dm.setCurrentAudioDeviceType (n, true);
                           s.saveAudioSettings();
                           refresh();
                       });
        showMenu (m, driver);
    };
    device.onOpen = [this, &dm]
    {
        PopupMenu m;
        if (auto* t = dm.getCurrentDeviceTypeObject())
        {
            t->scanForDevices();
            for (auto& n : t->getDeviceNames (false))
                m.addItem (n, true, n == dm.getAudioDeviceSetup().outputDeviceName,
                           [this, n]
                           {
                               apply (
                                   [n] (auto& q)
                                   {
                                       q.outputDeviceName = n;
                                       q.useDefaultOutputChannels = true;
                                   });
                           });
        }
        if (m.getNumItems() == 0)
            m.addItem ("No output devices found", false, false, [] {});
        showMenu (m, device);
    };
    rate.onOpen = [this, &dm]
    {
        PopupMenu m;
        if (auto* d = dm.getCurrentAudioDevice())
            for (double r : d->getAvailableSampleRates())
                if (r >= 44100)
                    m.addItem (String (r / 1000, std::fmod (r, 1000) > 1 ? 1 : 0) + " kHz", true, r == d->getCurrentSampleRate(),
                               [this, r] { apply ([r] (auto& q) { q.sampleRate = r; }); });
        showMenu (m, rate);
    };
    buffer.onOpen = [this, &dm]
    {
        PopupMenu m;
        if (auto* d = dm.getCurrentAudioDevice())
            for (int b : d->getAvailableBufferSizes())
                m.addItem (String (b) + " samples  (" + String (b * 1000.0 / d->getCurrentSampleRate(), 1) + " ms)", true,
                           b == d->getCurrentBufferSizeSamples(), [this, b] { apply ([b] (auto& q) { q.bufferSize = b; }); });
        showMenu (m, buffer);
    };
    input.setTooltip ("Used when a track is armed with its red dot in Arrange");
    input.onOpen = [this, &dm]
    {
        PopupMenu m;
        auto* t = dm.getCurrentDeviceTypeObject();
        const auto now = dm.getAudioDeviceSetup().inputDeviceName;
        auto choose = [this] (const String& n)
        {
            error = s.openInput (n);
            refresh();
        };
        m.addItem ("Off", true, ! s.hasInput(), [choose] { choose ({}); });
        if (t != nullptr)
        {
            t->scanForDevices();
            if (t->hasSeparateInputsAndOutputs())
                for (auto& n : t->getDeviceNames (true))
                    m.addItem (n, true, s.hasInput() && n == now, [choose, n] { choose (n); });
            else if (auto* d = dm.getCurrentAudioDevice())
                m.addItem (d->getName(), true, s.hasInput(), [choose, n = dm.getAudioDeviceSetup().outputDeviceName] { choose (n); });
        }
        showMenu (m, input);
    };
    inputChannel.prefix = "Input";
    inputChannel.setTooltip ("Which socket to record: one number is mono, two are stereo");
    inputChannel.onOpen = [this]
    {
        PopupMenu m;
        for (auto& n : s.inputChoices())
            m.addItem (n, true, n == inputChannel.getText(),
                       [this, n]
                       {
                           s.settings().setValue ("inputChannel", n);
                           s.inputChanged();
                           refresh();
                       });
        showMenu (m, inputChannel);
    };
    midi.onOpen = [this, &dm]
    {
        PopupMenu m;
        const auto in = MidiInput::getAvailableDevices();
        for (auto& d : in)
            m.addItem (d.name, true, dm.isMidiInputDeviceEnabled (d.identifier),
                       [this, &dm, id = d.identifier]
                       {
                           const bool on = ! dm.isMidiInputDeviceEnabled (id);
                           dm.setMidiInputDeviceEnabled (id, on);
                           s.settings().setValue ("midiOff:" + id, ! on);
                           refresh();
                       });
        if (in.isEmpty())
            m.addItem ("No MIDI devices connected", false, false, [] {});
        showMenu (m, midi);
    };
    scale.onOpen = [this]
    {
        PopupMenu m;
        const double now = s.settings().getDoubleValue ("uiScale", 1.0);
        for (int k : { 80, 90, 100, 110, 125, 150, 175, 200 })
            m.addItem (String (k) + " %", true, std::abs (now - k / 100.0) < 0.01,
                       [this, k]
                       {
                           s.settings().setValue ("uiScale", k / 100.0);
                           appearance();
                           refresh();
                       });
        showMenu (m, scale);
    };
    auto pick = [this] (Dropdown& d, const StringArray& names, const String& key)
    {
        d.onOpen = [this, &d, names, key]
        {
            PopupMenu m;
            for (auto& n : names)
                m.addItem (n, true, n == d.getText(),
                           [this, n, key]
                           {
                               s.settings().setValue (key, n);
                               appearance();
                               refresh();
                           });
            showMenu (m, d);
        };
    };
    pick (base, theme::bases(), "themeBase");
    pick (accent, theme::accents(), "themeAccent");
    pick (renderer, { "Hardware (Direct2D)", "Software" }, "renderer");
    test.onClick = [&dm] { dm.playTestSound(); };
    panel.onClick = [&dm]
    {
        if (auto* d = dm.getCurrentAudioDevice())
            d->showControlPanel();
    };
    done.onClick = [close] { MessageManager::callAsync ([close] { close(); }); };
    for (auto* c : std::initializer_list<Component*> { &driver, &device, &rate, &buffer, &input, &inputChannel, &midi, &scale, &base, &accent, &test,
                                                       &panel, &done })
        addAndMakeVisible (c);
#if JUCE_WINDOWS
    addAndMakeVisible (renderer);
#endif
    setSize (560, 632);
    refresh();
}

void SettingsPanel::apply (std::function<void (AudioDeviceManager::AudioDeviceSetup&)> f)
{
    const auto before = s.devices.getAudioDeviceSetup();
    const bool open = s.devices.getCurrentAudioDevice() != nullptr;
    auto q = before;
    f (q);
    error = s.devices.setAudioDeviceSetup (q, true);
    if (open && s.devices.getCurrentAudioDevice() == nullptr)
        s.devices.setAudioDeviceSetup (before, true); // keep what worked; the reason is shown below
    s.saveAudioSettings();
    s.inputChanged();
    refresh();
}

void SettingsPanel::refresh()
{
    auto& dm = s.devices;
    auto* d = dm.getCurrentAudioDevice();
    driver.setText (dm.getCurrentAudioDeviceType().isEmpty() ? "None" : dm.getCurrentAudioDeviceType());
    device.setText (d != nullptr ? d->getName() : String ("No device open"));
    rate.setText (
        d != nullptr ? String (d->getCurrentSampleRate() / 1000, std::fmod (d->getCurrentSampleRate(), 1000) > 1 ? 1 : 0) + " kHz"
                     : String ("-"));
    buffer.setText (d != nullptr ? String (d->getCurrentBufferSizeSamples()) + " samples  ("
                                       + String ((d->getCurrentBufferSizeSamples() + d->getOutputLatencyInSamples()) * 1000.0
                                                     / d->getCurrentSampleRate(),
                                                 1)
                                       + " ms total)"
                                 : String ("-"));
    const auto setup = dm.getAudioDeviceSetup();
    input.setText (! s.hasInput() ? String ("Off until you record") : setup.inputDeviceName.isNotEmpty() ? setup.inputDeviceName : d->getName());
    const auto choices = s.inputChoices();
    const auto want = s.settings().getValue ("inputChannel", "1");
    inputChannel.setText (choices.contains (want) ? want : choices[0]);
    inputChannel.setVisible (choices.size() > 1);
    int on = 0;
    for (auto& m : MidiInput::getAvailableDevices())
        on += dm.isMidiInputDeviceEnabled (m.identifier);
    midi.setText (on == 0 ? String ("None") : String (on) + (on == 1 ? " device active" : " devices active"));
    scale.setText (String (roundToInt (s.settings().getDoubleValue ("uiScale", 1.0) * 100)) + " %");
    base.setText (s.settings().getValue ("themeBase", "Charcoal"));
    accent.setText (s.settings().getValue ("themeAccent", "Mint"));
    renderer.setText (s.settings().getValue ("renderer", "Hardware (Direct2D)"));
    panel.setVisible (d != nullptr && d->hasControlPanel());
    test.setEnabled (d != nullptr);
    repaint();
}

void SettingsPanel::resized()
{
    auto r = getLocalBounds().reduced (24, 20);
    r.removeFromTop (64);
    auto row = [&] (Component& c, int w = 0)
    {
        auto q = r.removeFromTop (32);
        q.removeFromLeft (labelW);
        c.setBounds (w > 0 ? q.removeFromLeft (w) : q);
        r.removeFromTop (8);
    };
    row (driver);
    row (device);
    row (rate, 150);
    row (buffer, 240);
    {
        auto q = r.removeFromTop (32);
        q.removeFromLeft (labelW);
        inputChannel.setBounds (q.removeFromRight (112));
        q.removeFromRight (8);
        input.setBounds (q);
        r.removeFromTop (8);
    }
    row (midi, 240);
    {
        auto q = r.removeFromTop (32);
        q.removeFromLeft (labelW);
        test.setBounds (q.removeFromLeft (130));
        q.removeFromLeft (8);
        panel.setBounds (q.removeFromLeft (120));
    }
    r.removeFromTop (40);
    row (scale, 110);
    row (base, 150);
    row (accent, 150);
    if (renderer.isVisible())
        row (renderer, 200);
    done.setBounds (getLocalBounds().reduced (24, 20).removeFromBottom (34).removeFromRight (90));
}

void SettingsPanel::paint (Graphics& g)
{
    panelBack (g, *this);
    auto& t = theme::c();
    theme::text (g, "Settings", { 24, 18, 300, 28 }, 17, 600, t.text);
    auto label = [&] (const String& n, Component& c) { theme::text (g, n, { 24, c.getY(), labelW, 32 }, 13, 400, t.dim); };
    theme::text (g, "Audio and MIDI", { 24, 54, 300, 22 }, 12, 600, t.faint);
    label ("Driver", driver);
    label ("Output", device);
    label ("Sample rate", rate);
    label ("Buffer", buffer);
    label ("Recording", input);
    label ("MIDI input", midi);
    theme::text (g, "Appearance", { 24, scale.getY() - 32, 300, 22 }, 12, 600, t.faint);
    label ("Interface size", scale);
    label ("Theme", base);
    label ("Accent", accent);
    if (renderer.isVisible())
        label ("Drawing", renderer);
    if (error.isNotEmpty())
    {
        g.setColour (t.warn);
        g.setFont (theme::font (12));
        g.drawFittedText (error, { 24, getHeight() - 54, getWidth() - 140, 34 }, Justification::centredLeft, 2, 1.0f);
    }
}
}

//==============================================================================
namespace loom
{
struct UpdatePanel::Notes : Component
{
    std::vector<Release> releases;

    int layout (Graphics* g, int w) const
    {
        auto& t = theme::c();
        int y = 0;
        for (auto& r : releases)
        {
            if (g != nullptr)
            {
                theme::text (*g, r.version, { 0, y, 80, 22 }, 14, 600, t.text);
                theme::text (*g, r.date, { 80, y, w - 80, 22 }, 12, 400, t.faint);
            }
            y += 28;
            for (auto& c : r.changes)
            {
                AttributedString a (c);
                a.setFont (theme::font (13));
                a.setColour (t.dim);
                a.setLineSpacing (3);
                TextLayout l;
                l.createLayout (a, (float) w - 14);
                const int h = (int) std::ceil (l.getHeight());
                if (g != nullptr)
                {
                    g->setColour (t.accent);
                    g->fillEllipse (1, (float) y + 6, 4, 4);
                    l.draw (*g, juce::Rectangle<int> (14, y, w - 14, h).toFloat());
                }
                y += h + 6;
            }
            y += 14;
        }
        return y;
    }

    void paint (Graphics& g) override { layout (&g, getWidth()); }
};

UpdatePanel::UpdatePanel (Session& x, Updater& y, std::function<void()> i, std::function<void()> c)
    : s (x), u (y), install (std::move (i)), notes (std::make_unique<Notes>())
{
    setSize (480, 480);
    view.setViewedComponent (notes.get(), false);
    view.setScrollBarsShown (true, false);
    view.setScrollBarThickness (8);
    automatic.bind ({ "Check when Loom starts", "", "", 0, 1, 1, 0, Unit::toggle }, [this] { return autoCheck; },
                    [this] (float v, int)
                    {
                        autoCheck = v;
                        s.settings().setValue ("checkUpdates", v > 0.5f);
                    },
                    {});
    autoCheck = s.settings().getBoolValue ("checkUpdates", true) ? 1.0f : 0.0f;
    later.onClick = [this, c]
    {
        u.cancel();
        MessageManager::callAsync (c);
    };
    go.onClick = [this]
    {
        if (u.state() == Updater::State::ready)
            install();
        else if (u.feed().version.isNotEmpty() && newerVersion (u.feed().version, LOOM_VERSION))
            u.download();
        else
            u.check();
        refresh();
    };
    u.onChange = [this]
    {
        refresh();
        if (u.state() == Updater::State::ready)
            install();
    };
    for (auto* k : std::initializer_list<Component*> { &view, &go, &later, &automatic })
        addAndMakeVisible (k);
    if (u.state() != Updater::State::available)
        u.check();
    refresh();
}

UpdatePanel::~UpdatePanel()
{
    u.onChange = {};
    u.cancel();
}

void UpdatePanel::refresh()
{
    using S = Updater::State;
    const auto st = u.state();
    const bool newer = newerVersion (u.feed().version, LOOM_VERSION);
    title = newer ? "Loom Studio " + u.feed().version + " is available" : String ("Updates");
    detail = st == S::checking      ? String ("Looking for a new version...")
             : st == S::downloading ? String()
             : st == S::ready       ? String ("Ready to install")
             : st == S::failed      ? u.error()
             : newer                ? "You have " + String (LOOM_VERSION) + ". Loom closes, updates and opens again. Your beats are not touched."
                                    : "You have the newest version, " + String (LOOM_VERSION) + ".";
    notes->releases.clear();
    for (auto& r : newer ? u.feed().releases : parseChangelog (String::fromUTF8 (BinaryData::CHANGELOG_md, BinaryData::CHANGELOG_mdSize)))
        if (! newer || newerVersion (r.version, LOOM_VERSION))
            notes->releases.push_back (r);
    go.setVisible (newer || st == S::failed);
    go.setEnabled (st != S::downloading && st != S::checking);
    go.setButtonText (newer ? (st == S::ready ? "Install" : "Update now") : "Try again");
    later.setButtonText (st == S::downloading ? "Cancel" : newer ? "Later" : "Close");
    if (st == S::downloading)
        startTimerHz (20);
    else
        stopTimer();
    resized();
    repaint();
}

void UpdatePanel::paint (Graphics& g)
{
    panelBack (g, *this);
    auto& t = theme::c();
    auto r = getLocalBounds().reduced (24, 20);
    theme::text (g, title, r.removeFromTop (26), 17, 600, t.text);
    r.removeFromTop (4);
    auto line = r.removeFromTop (36);
    if (u.state() == Updater::State::downloading)
    {
        auto bar = line.removeFromTop (24).toFloat().withSizeKeepingCentre ((float) line.getWidth(), 6);
        g.setColour (t.raised);
        g.fillRoundedRectangle (bar, 3);
        g.setColour (t.accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, u.progress())), 3);
    }
    else
    {
        g.setColour (u.state() == Updater::State::failed ? t.warn : t.dim);
        g.setFont (theme::font (13));
        g.drawFittedText (detail, line, Justification::topLeft, 2, 1.0f);
    }
    theme::text (g, "Check when Loom starts", { automatic.getRight() + 8, automatic.getY(), 170, automatic.getHeight() }, 12, 400, t.dim);
}

void UpdatePanel::resized()
{
    auto r = getLocalBounds().reduced (24, 20);
    r.removeFromTop (74);
    auto b = r.removeFromBottom (34);
    r.removeFromBottom (14);
    if (go.isVisible())
    {
        go.setBounds (b.removeFromRight (jmax (110, go.idealWidth())));
        b.removeFromRight (8);
    }
    later.setBounds (b.removeFromRight (84));
    automatic.setBounds (b.removeFromLeft (36));
    view.setBounds (r);
    const int w = r.getWidth() - 14;
    notes->setSize (w, notes->layout (nullptr, w));
}
}
