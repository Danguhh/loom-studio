#include "MainComponent.h"
#include "../model/Demo.h"
#include "../model/FlpImport.h"
#include "../model/MidiIO.h"
#include "../model/Starters.h"

namespace loom
{
MainComponent::MainComponent (Session& x, LoomLook& l)
    : s (x),
      look (l),
      transport (x),
      browser (x),
      beat (x),
      compose (x),
      arrange (x),
      mix (std::make_unique<MixView> (x)),
      device (x),
      helper (x),
      home (x),
      updater (LOOM_UPDATE_URL, LOOM_VERSION, x.dataDir().getChildFile ("Updates"))
{
    browserW = jlimit (200, 460, s.settings().getIntValue ("browserW", 256));
    deviceH = jlimit (150, 420, s.settings().getIntValue ("deviceH", 260));
    for (auto* c : std::initializer_list<Component*> { &transport, &browser, &split, &beat, &compose, &arrange, mix.get(),
                                                       &hsplit, &device })
        addAndMakeVisible (c);
    addChildComponent (helper);
    addChildComponent (home);
    setWantsKeyboardFocus (true);
    split.begin = [this] { return browserW; };
    split.moved = [this] (int w)
    {
        browserW = jlimit (200, 460, w);
        s.settings().setValue ("browserW", browserW);
        resized();
    };
    hsplit.begin = [this] { return -deviceH; };
    hsplit.moved = [this] (int h)
    {
        deviceH = jlimit (150, 420, -h);
        s.settings().setValue ("deviceH", deviceH);
        resized();
    };
    device.onExpand = [this] { resized(); };
    device.onCollapse = [this] { toggle ("device", true); };
    beat.openPianoRoll = arrange.openPattern = [this]
    {
        s.setWorkspace (Workspace::compose);
        compose.centreOnNotes();
    };
    transport.onMenu = [this] (Component& c) { mainMenu (c); };
    transport.onHome = [this] { showHome (true); };
    transport.onHelper = [this] { run ("Show or hide the helper"); };
    helper.onClose = [this] { run ("Show or hide the helper"); };
    home.onBack = [this] { showHome (false); };
    home.onNew = [this] { newProject(); };
    home.onStyle = [this] (int i)
    {
        guardUnsaved (
            [this, i]
            {
                Random r;
                startFrom (write::createStarter (i, r), Workspace::beat, true); // random, so it cannot be made again
            });
    };
    home.onOpen = [this] (const File& f) { guardUnsaved ([this, f] { openFile (f); }); };
    home.onOpenOther = [this] { open(); };
    home.onDemo = [this] { openDemo(); };
    home.onSettings = [this] { run ("Settings"); };
    home.onRename = [this] (File f, String n) { renameBeat (f, n); };
    home.onDelete = [this] (File f) { deleteBeat (f); };
    home.onError = [this] (const String& a, const String& b) { message (a, b); };
    transport.onSearch = [this] { palette(); };
    transport.onAudioClick = [this] { run ("Settings"); };
    transport.onSave = [this] { save (false); };
    s.notify = [this] (const String& t) { toast (t); };
    s.showPluginList = [this] { pluginList(); };
    auto count = [this] { return s.plugins->plugins (true).size() + s.plugins->plugins (false).size(); };
    knownPlugins = count();
    s.plugins->onScanned = [this, count]
    {
        const int n = count(), fresh = n - knownPlugins;
        knownPlugins = n;
        browser.rescan();
        s.refreshEngine();
        if (fresh > 0 && modal == nullptr)
            toast (fresh == 1 ? "1 new plugin is ready to use" : String (fresh) + " new plugins are ready to use");
    };
    if (s.settings().getBoolValue ("scanAtStart", true))
        Timer::callAfterDelay (2500,
                               [self = SafePointer<MainComponent> (this)]
                               {
                                   if (self)
                                       self->s.plugins->scan (false);
                               });
    if (updater.enabled() && s.settings().getBoolValue ("checkUpdates", true))
        Timer::callAfterDelay (4000,
                               [self = SafePointer<MainComponent> (this)]
                               {
                                   if (self)
                                   {
                                       self->updater.onChange = [self] { self->offerUpdate(); };
                                       self->updater.check();
                                   }
                               });
    buildCommands();
    s.listeners.add (this);
    vblank = { this, [this]
               {
                   const double now = Time::getMillisecondCounterHiRes();
                   if (now - lastFrame > 15.0)
                   {
                       lastFrame = now;
                       s.onFrame();
                   }
               } };
    setSize (1600, 900);
    viewChanged();
}

MainComponent::~MainComponent()
{
    s.listeners.remove (this);
    s.plugins->onScanned = {};
    s.showPluginList = {};
    if (mixWindow)
        mixWindow->clearContentComponent();
}

String MainComponent::wsKey (const char* p) const
{
    return String (p) + "." + String ((int) s.workspace);
}

bool MainComponent::shown (const char* p, bool d) const
{
    return s.settings().getBoolValue (wsKey (p), d);
}

void MainComponent::toggle (const char* p, bool d)
{
    s.settings().setValue (wsKey (p), ! shown (p, d));
    resized();
}

void MainComponent::viewChanged()
{
    resized();
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    transport.setBounds (r.removeFromTop (56));
    const auto w = s.workspace;
    home.setBounds (getLocalBounds());
    if (modal)
        modal->setBounds (getLocalBounds());
    const bool hp = s.settings().getBoolValue ("helper", false),
               br = shown ("browser", w != Workspace::mix && w != Workspace::compose)
                    && ! (hp && getWidth() < 1250), // the helper takes its place when there is no room for both
               dv = (w == Workspace::beat || w == Workspace::compose) && shown ("device", w == Workspace::beat);
    if (hp)
    {
        helper.setBounds (r.removeFromRight (300));
        r.removeFromRight (6);
    }
    helper.setVisible (hp);
    transport.setHelper (hp);
    browser.setVisible (br);
    split.setVisible (br);
    if (br)
    {
        browser.setBounds (r.removeFromLeft (browserW));
        split.setBounds (r.removeFromLeft (6));
    }
    device.setVisible (dv);
    const bool tall = device.expanded();
    hsplit.setVisible (dv && tall);
    if (dv)
    {
        device.setBounds (r.removeFromBottom (tall ? jmin (deviceH, r.getHeight() / 2) : DevicePanel::compactHeight));
        auto gap = r.removeFromBottom (6);
        if (tall)
            hsplit.setBounds (gap);
    }
    beat.setVisible (w == Workspace::beat);
    compose.setVisible (w == Workspace::compose);
    arrange.setVisible (w == Workspace::arrange);
    if (w == Workspace::beat)
        beat.setBounds (r);
    if (w == Workspace::compose)
        compose.setBounds (r);
    if (w == Workspace::arrange)
        arrange.setBounds (r);
    if (! mixWindow)
    {
        mix->setVisible (w == Workspace::mix);
        if (w == Workspace::mix)
            mix->setBounds (r);
    }
}

void MainComponent::paint (Graphics& g)
{
    g.fillAll (theme::c().window);
    if (mixWindow && s.workspace == Workspace::mix)
        theme::text (g, "The mixer is open in its own window", getLocalBounds(), 15, 400, theme::c().faint,
                     Justification::centred);
}

void MainComponent::frame()
{
    if (toastAlpha > 0 && (toastAlpha -= 0.006f) <= 0)
        for (auto* c : getChildren())
            if (c->getName() == "toast")
            {
                delete c;
                break;
            }
}

void MainComponent::toast (const String& t)
{
    struct Toast : Component
    {
        String text;

        void paint (Graphics& g) override
        {
            g.setColour (theme::c().hover);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
            theme::text (g, text, getLocalBounds(), 13, 500, theme::c().text, Justification::centred);
        }
    };

    for (auto* c : getChildren())
        if (c->getName() == "toast")
        {
            delete c;
            break;
        }
    auto* q = new Toast();
    q->setName ("toast");
    q->text = t;
    q->setInterceptsMouseClicks (false, false);
    const int w = GlyphArrangement::getStringWidthInt (theme::font (13, 500), t) + 40;
    q->setBounds ((getWidth() - w) / 2, getHeight() - 64, w, 36);
    addAndMakeVisible (q);
    toastAlpha = 1.2f;
}

void MainComponent::showModal (std::unique_ptr<Component> c, bool top, bool can)
{
    closeModal();
    modal = std::make_unique<Modal> (std::move (c),
                                     can ? std::function<void()> (
                                               [this]
                                               {
                                                   MessageManager::callAsync (
                                                       [self = SafePointer<MainComponent> (this)]
                                                       {
                                                           if (self == nullptr || self->modal == nullptr)
                                                               return;
                                                           auto* e = dynamic_cast<ExportPanel*> (self->modal->panel.get());
                                                           if (e == nullptr || ! e->busy())
                                                               self->closeModal();
                                                       });
                                               })
                                         : std::function<void()>(),
                                     top);
    addAndMakeVisible (*modal);
    pluginWindows.stepAside (true);
    modal->toFront (false);
    modal->setBounds (getLocalBounds());
    if (! top)
        modal->grabKeyboardFocus();
}

void MainComponent::closeModal()
{
    if (modal)
    {
        modal.reset();
        pluginWindows.stepAside (home.isVisible());
        grabKeyboardFocus();
    }
}

void MainComponent::message (const String& t, const String& b, std::vector<std::pair<String, std::function<void()>>> bs)
{
    if (bs.empty())
        bs.push_back ({ "OK", {} });
    showModal (std::make_unique<MessagePanel> (t, b, std::move (bs), [this] { closeModal(); }), false, false);
}

void MainComponent::remember (const File& f)
{
    StringArray r;
    r.addLines (s.settings().getValue ("recent"));
    r.removeString (f.getFullPathName());
    r.insert (0, f.getFullPathName());
    r.removeRange (300, r.size()); // the home screen lists beats kept in other folders from this
    s.settings().setValue ("recent", r.joinIntoString ("\n"));
}

void MainComponent::openFile (const File& f)
{
    const auto r = s.doc.load (f);
    if (r.failed())
    {
        message ("Could not open the project", r.getErrorMessage());
        return;
    }
    remember (f);
    begun = true;
    s.afterLoad();
    showHome (false);
    arrange.fit();
    compose.centreOnNotes();
    const auto missing = s.doc.missingSamples();
    if (! missing.isEmpty())
        message ("Some samples are missing", String (missing.size()) + " audio files could not be found:\n"
                                                 + missing.joinIntoString ("\n", 0, 3) + (missing.size() > 3 ? "\n..." : "")
                                                 + "\nThe rest of the project is intact.");
}

void MainComponent::guardUnsaved (std::function<void()> then)
{
    if (! s.doc.isDirty())
    {
        then();
        return;
    }
    message ("Save changes to " + s.project().name + "?", "Changes since the last save will be lost otherwise.",
             { { "Save", [this, then] { save (false, then); } }, { "Don't save", then }, { "Cancel", {} } });
}

void MainComponent::newProject()
{
    guardUnsaved (
        [this]
        {
            startFrom (Project::createDefault(), Workspace::beat);
        });
}

void MainComponent::startFrom (Project p, Workspace w, bool unsaved)
{
    s.doc.reset (std::move (p), unsaved);
    begun = true;
    s.afterLoad();
    showHome (false);
    arrange.fit();
    compose.centreOnNotes();
    s.setWorkspace (w);
}

void MainComponent::openDemo()
{
    guardUnsaved ([this] { startFrom (createDemoProject(), Workspace::arrange); });
}

void MainComponent::showHome (bool b)
{
    s.endAudition();
    if (b && s.isPlaying())
        s.stop();
    home.hasProject = begun;
    pluginWindows.stepAside (b || modal != nullptr);
    if (home.isVisible() != b)
        home.setVisible (b);
    else if (b)
        home.refresh();
    if (b)
    {
        home.toFront (false);
        home.resized();
        if (modal)
            modal->toFront (false);
    }
    if (isShowing())
        grabKeyboardFocus();
}

void MainComponent::forget (const File& gone, const File& now)
{
    StringArray r;
    r.addLines (s.settings().getValue ("recent"));
    const int i = r.indexOf (gone.getFullPathName());
    if (i >= 0)
    {
        if (now == File())
            r.remove (i);
        else
            r.set (i, now.getFullPathName());
    }
    s.settings().setValue ("recent", r.joinIntoString ("\n"));
}

void MainComponent::renameBeat (File f, const String& now)
{
    showModal (std::make_unique<NamePanel> (
                   "Rename beat", String(), now, "Rename",
                   [this, f] (const String& n)
                   {
                       const bool current = f == s.doc.file();
                       if (current && s.doc.isDirty())
                           if (const auto r = s.doc.save (f); r.failed())
                           {
                               message ("Could not save the beat first", r.getErrorMessage());
                               return;
                           }
                       File to = f;
                       if (const auto r = library::rename (to, n); r.failed())
                       {
                           message ("Could not rename the beat", r.getErrorMessage());
                           return;
                       }
                       forget (f, to);
                       if (current) // its samples may have moved with it
                       {
                           s.doc.load (to);
                           s.afterLoad();
                       }
                       showHome (true);
                   },
                   [this] { closeModal(); }),
               false, false);
}

void MainComponent::deleteBeat (const File& f)
{
    message ("Move " + f.getFileNameWithoutExtension() + " to the Recycle Bin?",
             "The beat and the samples saved with it can be restored from there.",
             { { "Move to Recycle Bin",
                 [this, f]
                 {
                     if (const auto r = library::moveToTrash (f); r.failed())
                         message ("Could not delete the beat", r.getErrorMessage());
                     else
                         forget (f);
                     home.refresh();
                 } },
               { "Cancel", {} } });
}

void MainComponent::choose (const String& title, const String& pattern, const String& key, std::function<void (const File&)> fn)
{
    chooser = std::make_unique<FileChooser> (
        title, File (s.settings().getValue (key, File::getSpecialLocation (File::userDocumentsDirectory).getFullPathName())), pattern);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this, key, fn] (const FileChooser& f)
                          {
                              if (! f.getResult().existsAsFile())
                                  return;
                              s.settings().setValue (key, f.getResult().getParentDirectory().getFullPathName());
                              fn (f.getResult());
                          });
}

void MainComponent::open()
{
    choose ("Open", "*.loom;*.flp;*.mid;*.midi", "projectDir", [this] (const File& f) { openAny (f); });
}

void MainComponent::openAny (const File& f)
{
    if (f.hasFileExtension ("flp"))
        guardUnsaved ([this, f] { importFl (f); });
    else if (f.hasFileExtension ("mid;midi"))
        addMidi (f);
    else
        guardUnsaved ([this, f] { openFile (f); });
}

void MainComponent::importFl (const File& f)
{
    auto r = importFlp (f, s.plugins->plugins (true));
    if (r.status.failed())
    {
        message ("Could not open the FL Studio project", r.status.getErrorMessage());
        return;
    }
    auto count = [] (int n, const char* one) { return String (n) + " " + one + (n == 1 ? "" : "s"); };
    auto some = [] (const StringArray& v) { return v.joinIntoString (", ", 0, 4) + (v.size() > 4 ? " and " + String (v.size() - 4) + " more" : ""); };
    String t = count ((int) r.project.channels.size(), "channel") + ", " + count (r.patterns, "pattern") + ", " + count (r.notes, "note") + " and "
               + count (r.clips, "playlist clip") + " came across, with tempo and mixer levels.";
    if (! r.replaced.isEmpty())
        t << "\nPlayed by Loom instruments, so they sound different: " << some (r.replaced).replace (" -> ", " as ");
    if (! r.plugins.isEmpty())
        t << "\nYour own plugins were loaded with their default sound: " << some (r.plugins);
    if (! r.missing.isEmpty())
        t << "\nSamples not found on this computer: " << some (r.missing);
    if (r.effects + r.automations > 0)
        t << "\nNot carried over: " << count (r.effects, "mixer effect") << " and " << count (r.automations, "automation clip") << ".";
    startFrom (std::move (r.project), Workspace::arrange, true);
    message ("Opened from FL Studio" + (r.version.isEmpty() ? String() : " " + r.version), t);
}

void MainComponent::addMidi (const File& f)
{
    MidiImport r;
    if (! begun)
    {
        auto p = Project::createDefault();
        r = importMidi (p, f);
        if (r.status.wasOk())
        {
            p.name = f.getFileNameWithoutExtension();
            startFrom (std::move (p), Workspace::compose, true);
        }
    }
    else
        s.edit ("Import MIDI", [&] (Project& p) { r = importMidi (p, f); });
    if (r.status.failed())
    {
        message ("Could not read the MIDI file", r.status.getErrorMessage());
        return;
    }
    showHome (false);
    if (r.patternId != 0)
        s.selectPattern (r.patternId);
    if (auto* p = s.pattern(); p != nullptr && ! p->parts.empty())
        s.selectChannel (p->parts[0].channelId);
    arrange.fit();
    compose.centreOnNotes();
    toast (String (r.channels) + (r.channels == 1 ? " part" : " parts") + " imported into " + String (r.patterns) + (r.patterns == 1 ? " pattern" : " patterns"));
}

void MainComponent::saveMidi (bool song)
{
    if (song && s.project().songEnd() == 0)
    {
        toast ("The arrangement is empty. Add clips in Arrange first.");
        return;
    }
    const auto name = song ? s.project().name : s.pattern()->name;
    const File dir (s.settings().getValue ("midiDir", File::getSpecialLocation (File::userDocumentsDirectory).getFullPathName()));
    chooser = std::make_unique<FileChooser> ("Export MIDI", dir.getChildFile (File::createLegalFileName (name) + ".mid"), "*.mid");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this, song] (const FileChooser& c)
                          {
                              if (c.getResult() == File())
                                  return;
                              const auto f = c.getResult().withFileExtension ("mid");
                              s.settings().setValue ("midiDir", f.getParentDirectory().getFullPathName());
                              if (const auto r = exportMidi (s.project(), song ? 0 : s.patternId, f); r.failed())
                                  message ("Could not export the MIDI file", r.getErrorMessage());
                              else
                                  toast ("Saved " + f.getFileName());
                          });
}

void MainComponent::pluginList()
{
    showModal (std::make_unique<PluginsPanel> (s, [this] { closeModal(); }), false, true);
}

void MainComponent::save (bool as, std::function<void()> then)
{
    auto write = [this, then] (const File& f)
    {
        const auto r = s.doc.save (f);
        if (r.failed())
        {
            message ("Could not save the project", r.getErrorMessage());
            return;
        }
        Document::clearRecovery (s.dataDir().getChildFile ("Recovery"));
        remember (s.doc.file());
        toast ("Saved " + s.doc.file().getFileName());
        if (then)
            then();
    };
    if (! as && s.doc.file() != File())
    {
        write (s.doc.file());
        return;
    }
    if (! as)
    {
        const auto folder = HomeView::folder (s);
        showModal (std::make_unique<NamePanel> (
                       "Save this beat", "Goes into " + folder.getFullPathName(), s.project().name, "Save",
                       [write, folder] (const String& n) { write (library::freeName (folder, n)); }, [this] { closeModal(); },
                       std::pair<String, std::function<void()>> ("Choose a place...", [this, then] { save (true, then); })),
                   false, false);
        return;
    }
    auto dir = File (s.settings().getValue ("projectDir", HomeView::folder (s).getFullPathName()));
    dir.createDirectory();
    chooser = std::make_unique<FileChooser> ("Save project", dir.getChildFile (s.project().name + ".loom"), "*.loom");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::warnAboutOverwriting,
                          [this, write] (const FileChooser& f)
                          {
                              if (f.getResult() == File())
                                  return;
                              s.settings().setValue ("projectDir", f.getResult().getParentDirectory().getFullPathName());
                              write (f.getResult());
                          });
}

void MainComponent::updates()
{
    showModal (std::make_unique<UpdatePanel> (s, updater, [this] { installUpdate(); }, [this] { closeModal(); }), false, false);
}

// Found while starting: say so once a day per version, and never in the middle of something.
void MainComponent::offerUpdate()
{
    if (dynamic_cast<UpdatePanel*> (modal != nullptr ? modal->panel.get() : nullptr) != nullptr)
        return; // already looking at it
    updater.onChange = {};
    const auto key = updater.feed().version + " " + Time::getCurrentTime().formatted ("%Y-%m-%d");
    if (updater.state() != Updater::State::available || s.settings().getValue ("updateOffered") == key)
        return;
    if (modal != nullptr || s.isPlaying())
    {
        Timer::callAfterDelay (20000,
                               [self = SafePointer<MainComponent> (this)]
                               {
                                   if (self)
                                       self->offerUpdate();
                               });
        return;
    }
    s.settings().setValue ("updateOffered", key);
    updates();
}

void MainComponent::installUpdate()
{
    MessageManager::callAsync (
        [self = SafePointer<MainComponent> (this)]
        {
            if (self == nullptr)
                return;
            self->closeModal();
            self->guardUnsaved (
                [self]
                {
                    if (! self->updater.install())
                    {
                        self->message ("The update could not be started", "Your version still works. Open Updates in the menu to try again.");
                        return;
                    }
                    Document::clearRecovery (self->s.dataDir().getChildFile ("Recovery"));
                    JUCEApplication::getInstance()->quit();
                });
        });
}

void MainComponent::requestQuit()
{
    if (modal != nullptr)
    {
        if (auto* e = dynamic_cast<ExportPanel*> (modal->panel.get()); e != nullptr && e->busy())
        {
            toast ("Still exporting. Cancel the export first.");
            return;
        }
        closeModal();
    }
    if (s.takeRunning())
        s.stop();
    guardUnsaved (
        [this]
        {
            Document::clearRecovery (s.dataDir().getChildFile ("Recovery"));
            JUCEApplication::getInstance()->quit();
        });
}

void MainComponent::started()
{
    if (! begun) // unless a beat was opened by double-clicking its file
        showHome (true);
    const auto dir = s.dataDir().getChildFile ("Recovery");
    if (Document::hasRecovery (dir))
        message ("Recover unsaved work?", "Loom Studio did not close normally last time. A recent automatic backup is available.",
                 { { "Recover",
                     [this, dir]
                     {
                         if (s.doc.restoreRecovery (dir))
                         {
                             begun = true;
                             s.afterLoad();
                             showHome (false);
                             arrange.fit();
                             toast ("Recovered. Save the project to keep it.");
                         }
                         else
                             message ("Recovery failed", "The automatic backup could not be read.");
                     } },
                   { "Discard", [dir] { Document::clearRecovery (dir); } } });
    else if (s.plugins->blockedAtStart.isNotEmpty())
        message (s.plugins->blockedAtStart + " was switched off",
                 "Loom closed while this plugin was loading, so it is not loaded again on its own. You can allow it again under Plugins in the menu.");
    else
        grabKeyboardFocus();
}

void MainComponent::applyScale (Session& s)
{
    // Never scale past the point where the smallest usable window stops fitting on the display.
    auto& desktop = Desktop::getInstance();
    float scale = (float) jlimit (0.5, 3.0, s.settings().getDoubleValue ("uiScale", 1.0));
    if (auto* d = desktop.getDisplays().getPrimaryDisplay())
    {
        const float now = desktop.getGlobalScaleFactor();
        scale = jmin (scale, jmax (0.5f, jmin ((float) d->userArea.getWidth() * now / (float) minWidth,
                                               (float) d->userArea.getHeight() * now / (float) minHeight)));
    }
    if (std::abs (scale - desktop.getGlobalScaleFactor()) > 0.001f)
        desktop.setGlobalScaleFactor (scale);
}

void MainComponent::applyAppearance()
{
    theme::set (s.settings().getValue ("themeBase", "Charcoal"), s.settings().getValue ("themeAccent", "Mint"));
    look.refresh();
    applyScale (s);
    if (auto* w = dynamic_cast<ResizableWindow*> (getTopLevelComponent()); w != nullptr && ! w->isFullScreen())
        if (w->getWidth() < minWidth || w->getHeight() < minHeight)
            w->centreWithSize (jmax (minWidth, w->getWidth()), jmax (minHeight, w->getHeight()));
    look.softwareRendering = s.settings().getValue ("renderer").startsWith ("Software");
    LoomLook::useRenderer (*this, look.softwareRendering);
    pluginWindows.software = look.softwareRendering;
    sendLookAndFeelChange();
    std::function<void (Component&)> all = [&] (Component& c)
    {
        c.repaint();
        for (auto* k : c.getChildren())
            all (*k);
    };
    all (*this);
}

void MainComponent::detachMixer()
{
    if (mixWindow)
    {
        mixWindow->clearContentComponent();
        mixWindow.reset();
        addAndMakeVisible (*mix);
        resized();
        repaint();
        return;
    }

    struct W : DocumentWindow
    {
        std::function<void()> closed;

        W() : DocumentWindow ("Mixer", theme::c().window, allButtons) {}

        void closeButtonPressed() override
        {
            MessageManager::callAsync ([c = closed] { c(); });
        }
    };

    auto w = std::make_unique<W>();
    w->closed = [this]
    {
        if (mixWindow)
            detachMixer();
    };
    w->setUsingNativeTitleBar (true);
    w->setResizable (true, false);
    mix->setVisible (true);
    mix->setSize (1200, 700);
    w->setContentNonOwned (mix.get(), true);
    w->centreWithSize (1200, 700);
    w->setVisible (true);
    LoomLook::useRenderer (*w, look.softwareRendering);
    mixWindow = std::move (w);
    repaint();
}

//==============================================================================
void MainComponent::buildCommands()
{
    const int ctrl = ModifierKeys::ctrlModifier, cs = ModifierKeys::ctrlModifier | ModifierKeys::shiftModifier;
    auto add = [this] (const String& n, KeyPress k, std::function<void()> f, const String& hint = {})
    { commands.push_back ({ n, hint, k, std::move (f) }); };
    auto K = [] (int c, int m = 0) { return KeyPress (c, m, 0); };
    add ("New project", K ('N', ctrl), [this] { newProject(); });
    add ("Open project...", K ('O', ctrl), [this] { open(); });
    add ("Save project", K ('S', ctrl), [this] { save (false); });
    add ("Save project as...", K ('S', cs), [this] { save (true); });
    add (
        "Export audio...", K ('R', ctrl), [this]
        { showModal (std::make_unique<ExportPanel> (s, [this] { closeModal(); }), false, true); }, "render wav flac mp3 bounce stems");
    add ("Import FL Studio project...", {},
         [this] { choose ("Import FL Studio project", "*.flp", "flDir", [this] (const File& f) { openAny (f); }); }, "flp open");
    add ("Import MIDI file...", {}, [this] { choose ("Import MIDI file", "*.mid;*.midi", "midiDir", [this] (const File& f) { addMidi (f); }); });
    add ("Export this pattern as MIDI...", {}, [this] { saveMidi (false); });
    add ("Export the song as MIDI...", {}, [this] { saveMidi (true); });
    if (updater.enabled())
        add ("Updates and what's new", {}, [this] { updates(); }, "update version changelog");
    add ("Plugins", {}, [this] { pluginList(); }, "vst vst3 scan manage folders");
    add ("Open the demo beat", {}, [this] { openDemo(); });
    add ("All your beats", K ('H', cs), [this] { showHome (true); }, "home project library browser start screen");
    add (
        "Show or hide the helper", K ('H', ctrl),
        [this]
        {
            s.settings().setValue ("helper", ! s.settings().getBoolValue ("helper", false));
            resized();
        },
        "suggestions ideas assistant ai");
    add ("Undo", K ('Z', ctrl), [this] { s.doc.undo(); });
    add ("Redo", K ('Y', ctrl), [this] { s.doc.redo(); });
    add ("Redo (alternative)", K ('Z', cs), [this] { s.doc.redo(); });
    add ("Play or stop", K (KeyPress::spaceKey), [this] { s.togglePlay(); });
    add ("Return to start", K (KeyPress::homeKey), [this] { s.seek (0); }, "rewind");
    add ("Arm recording", K ('R'), [this] { s.setRecordArmed (! s.recordArmed); });
    add ("Capture what you just played", K ('R', cs), [this] { s.capture(); }, "retrospective dump score log recall missed take");
    add ("Hear the input while recording", {},
         [this]
         {
             s.setMonitoring (! s.monitoring());
             toast (s.monitoring() ? "The input of an armed track is heard" : "The input is not heard");
         },
         "monitor microphone");
    add ("Toggle loop", K ('L'), [this] { s.setLooping (! s.looping); });
    add ("Toggle metronome", K ('K'), [this] { s.setMetronome (! s.metronome); }, "click");
    add ("Switch between pattern and song playback", K ('T'),
         [this] { s.setMode (s.engine.mode() == Engine::Mode::song ? Engine::Mode::pattern : Engine::Mode::song); });
    const char* names[] = { "Go to Beat", "Go to Compose", "Go to Arrange", "Go to Mix" };
    for (int i = 0; i < 4; ++i)
        add (names[i], K (KeyPress::F1Key + i), [this, i] { s.setWorkspace ((Workspace) i); }, "workspace view");
    add (
        "Show or hide browser", K ('B', ctrl),
        [this] { toggle ("browser", s.workspace != Workspace::mix && s.workspace != Workspace::compose); }, "panel sidebar");
    add (
        "Show or hide instrument panel", K ('I', ctrl), [this] { toggle ("device", s.workspace == Workspace::beat); },
        "panel device");
    add ("Open the mixer in its own window, or put it back", K ('M', cs), [this] { detachMixer(); }, "detach");
    add (
        "Play notes with the computer keyboard", K ('T', ctrl),
        [this]
        {
            s.typingKeyboard = ! s.typingKeyboard;
            s.viewChanged();
        },
        "typing piano");
    add ("Find a command", K ('K', ctrl), [this] { palette(); }, "search palette");
    add ("New pattern", K ('N', cs),
         [this]
         {
             int id = 0;
             s.edit ("New pattern",
                     [&] (Project& p) { id = p.addPattern ("Pattern " + String (p.patterns.size() + 1), p.barTicks()); });
             s.selectPattern (id);
         });
    add ("Duplicate pattern", K ('D', cs), [this] { PatternBar::duplicate (s, false); });
    add ("Make a pattern variation", {}, [this] { PatternBar::duplicate (s, true); });
    add ("Next pattern", K (KeyPress::pageDownKey),
         [this]
         {
             auto& v = s.project().patterns;
             for (size_t i = 0; i + 1 < v.size(); ++i)
                 if (v[i]->id == s.patternId)
                 {
                     s.selectPattern (v[i + 1]->id);
                     break;
                 }
         });
    add ("Previous pattern", K (KeyPress::pageUpKey),
         [this]
         {
             auto& v = s.project().patterns;
             for (size_t i = 1; i < v.size(); ++i)
                 if (v[i]->id == s.patternId)
                 {
                     s.selectPattern (v[i - 1]->id);
                     break;
                 }
         });
    for (int i = 0; i < (int) InstrumentType::count; ++i)
        add (
            "Add " + String (def ((InstrumentType) i).name) + " channel", {},
            [this, i] { s.addInstrument ((InstrumentType) i); },
            "instrument synth");
    add ("Add arrangement track", {}, [this] { s.edit ("Add track", [] (Project& p) { p.addLane(); }); });
    add ("Clear loop region", {}, [this] { s.edit ("Clear loop", [] (Project& p) { p.loopStart = p.loopEnd = 0; }); });
    add (
        "Stop all sound", K (KeyPress::escapeKey, cs),
        [this]
        {
            s.stop();
            s.engine.panic();
        },
        "panic");
    add (
        "Settings", K (',', ctrl),
        [this]
        {
            showModal (std::make_unique<SettingsPanel> (s, [this] { closeModal(); }, [this] { applyAppearance(); }), false, true);
        },
        "audio device midi theme scale");
    for (int sig : { 3, 4, 5, 6, 7 })
        add ("Time signature " + String (sig) + (sig >= 6 ? "/8" : "/4"), {},
             [this, sig]
             {
                 s.edit ("Time signature",
                         [&] (Project& p)
                         {
                             p.sigNum = sig;
                             p.sigDen = sig >= 6 ? 8 : 4;
                         });
             });
    add ("Quit", K ('Q', cs), [this] { requestQuit(); });
}

void MainComponent::run (const String& n)
{
    for (auto& c : commands)
        if (c.name == n)
        {
            auto f = c.run;
            f();
            return;
        }
}

void MainComponent::palette()
{
    auto v = commands;
    std::erase_if (v, [] (auto& c) { return c.name.contains ("alternative") || c.name == "Find a command"; });
    showModal (std::make_unique<CommandPalette> (std::move (v), [this] { closeModal(); }), true);
}

void MainComponent::mainMenu (Component& at)
{
    PopupMenu m, recent, view, in, out;
    auto item = [this] (PopupMenu& to, const String& n, const String& label = {})
    {
        for (auto& c : commands)
            if (c.name == n)
            {
                PopupMenu::Item it (label.isEmpty() ? n : label);
                it.shortcutKeyDescription = shortcutText (c.key);
                it.action = c.run;
                to.addItem (std::move (it));
            }
    };
    item (m, "All your beats");
    item (m, "New project", "New beat");
    item (m, "Open project...", "Open file...");
    StringArray r;
    r.addLines (s.settings().getValue ("recent"));
    for (auto& path : r)
        if (const File f (path); recent.getNumItems() < 10 && f.existsAsFile())
            recent.addItem (f.getFileNameWithoutExtension(), [this, f] { guardUnsaved ([this, f] { openFile (f); }); });
    m.addSubMenu ("Open recent", recent, recent.getNumItems() > 0);
    m.addSeparator();
    item (m, "Save project", "Save");
    item (m, "Save project as...", "Save as...");
    item (out, "Export audio...", "Audio...");
    item (out, "Export this pattern as MIDI...", "This pattern as MIDI...");
    item (out, "Export the song as MIDI...", "The song as MIDI...");
    item (in, "Import FL Studio project...", "FL Studio project...");
    item (in, "Import MIDI file...", "MIDI file...");
    m.addSubMenu ("Import", in);
    m.addSubMenu ("Export", out);
    m.addSeparator();
    item (view, "Show or hide browser", "Browser");
    if (s.workspace == Workspace::beat || s.workspace == Workspace::compose)
        item (view, "Show or hide instrument panel", "Instrument panel");
    item (view, "Show or hide the helper", "Helper");
    item (view, "Open the mixer in its own window, or put it back", mixWindow ? "Put the mixer back" : "Mixer in its own window");
    m.addSubMenu ("View", view);
    PopupMenu sig;
    for (int k : { 3, 4, 5, 6, 7 })
    {
        const String n = String (k) + (k >= 6 ? "/8" : "/4");
        PopupMenu::Item it (n);
        it.isTicked = s.project().sigNum == k;
        it.action = [this, n] { run ("Time signature " + n); };
        sig.addItem (std::move (it));
    }
    m.addSubMenu ("Time signature", sig);
    item (m, "Find a command");
    item (m, "Plugins", "Plugins...");
    item (m, "Settings", "Settings...");
    m.addSeparator();
    if (updater.enabled())
        item (m, "Updates and what's new", "Updates...");
    m.addItem ("About Loom Studio",
               [this]
               {
                   message (
                       "Loom Studio " + JUCEApplication::getInstance()->getApplicationVersion(),
                       "Free software under the GNU AGPL v3. Built with JUCE, the Steinberg VST3 and ASIO SDKs, the LAME MP3 encoder and the "
                       "Inter typeface. All factory sounds are original. VST is a registered trademark, and ASIO is a trademark and software, of "
                       "Steinberg Media Technologies GmbH.");
               });
    item (m, "Quit");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (at).withMinimumWidth (250).withStandardItemHeight (28));
}

//==============================================================================
static const char* const lowKeys = "ZSXDCVGBHNJM";
static const char* const highKeys = "Q2W3ER5T6Y7UI9O0P";

bool MainComponent::keyStateChanged (bool)
{
    if (! s.typingKeyboard || modal != nullptr || home.isVisible() || ModifierKeys::currentModifiers.isCtrlDown()
        || dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr)
    {
        for (auto& [k, p] : keysDown)
            s.engine.noteOff (p >> 8, p & 255);
        keysDown.clear();
        return false;
    }
    bool used = false;
    auto scan = [&] (const char* row, int base)
    {
        for (int i = 0; row[i] != 0; ++i)
        {
            const int code = row[i], pitch = base + i;
            const bool down = KeyPress::isKeyCurrentlyDown (code)
                              || KeyPress::isKeyCurrentlyDown (CharacterFunctions::toLowerCase ((juce_wchar) code));
            if (down && ! keysDown.count (code))
            {
                keysDown[code] = (s.channelId << 8) | pitch;
                s.engine.noteOn (s.channelId, pitch, 0.8f);
                used = true;
            }
            else if (! down && keysDown.count (code))
            {
                s.engine.noteOff (keysDown[code] >> 8, keysDown[code] & 255);
                keysDown.erase (code);
                used = true;
            }
        }
    };
    auto* c = s.channel();
    const int base = c != nullptr && c->root < 48 ? 36 : 60;
    scan (lowKeys, base - 12 + (base == 36 ? 12 : 0));
    scan (highKeys, base + (base == 36 ? 12 : 0));
    return used;
}

bool MainComponent::keyPressed (const KeyPress& k)
{
    if (modal != nullptr)
        return modal->keyPressed (k);
    const bool plain = ! k.getModifiers().isCtrlDown() && ! k.getModifiers().isAltDown();
    if (s.typingKeyboard && plain
        && (String (lowKeys) + highKeys).containsChar (CharacterFunctions::toUpperCase ((juce_wchar) k.getKeyCode())))
        return true;
    const KeyPress up (CharacterFunctions::toUpperCase ((juce_wchar) k.getKeyCode()), k.getModifiers(), 0);
    const auto& use = k.getKeyCode() < 128 ? up : k;
    bool done = false;
    if (home.isVisible())
    {
        if (home.key (use))
            return true;
        for (const char* n : { "New project", "Open project...", "Settings", "Quit" })
            for (auto& c : commands)
                if (c.name == n && c.key.getKeyCode() == use.getKeyCode() && c.key.getModifiers() == use.getModifiers())
                {
                    run (n);
                    return true;
                }
        return false;
    }
    if (s.workspace == Workspace::beat)
        done = beat.key (use);
    else if (s.workspace == Workspace::compose)
        done = compose.key (use);
    else if (s.workspace == Workspace::arrange)
        done = arrange.key (use);
    else if (! mixWindow)
        done = mix->key (use);
    if (done)
        return true;
    for (auto& c : commands)
        if (c.key.isValid() && c.key.getKeyCode() == use.getKeyCode()
            && c.key.getModifiers().withoutMouseButtons() == use.getModifiers().withoutMouseButtons())
        {
            auto f = c.run;
            f();
            return true;
        }
    return false;
}
}
