#include "../ui/MainComponent.h"
#include "BinaryData.h"
#if JUCE_WINDOWS
    #include <windows.h>
    #include <dwmapi.h>
#endif

namespace loom
{
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (Session& s, LoomLook& look) : DocumentWindow ("Loom Studio", theme::c().window, allButtons)
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        main = new MainComponent (s, look);
        setContentOwned (main, true);
        main->onTitleChange = [this, &s]
        {
            const auto t = (s.doc.isDirty() ? "*" : "") + s.project().name + " - Loom Studio";
            if (getName() != t)
                setName (t);
        };
        setResizeLimits (MainComponent::minWidth, MainComponent::minHeight, 16384, 10000);
        const auto state = s.settings().getValue ("window");
        bool maximise = false;
        if (state.isEmpty() || ! restoreWindowStateFromString (state))
        {
            // A real size first, so that un-maximising on a small screen gives a usable window.
            const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
            centreWithSize (juce::jmin (1760, area.getWidth() - 40), juce::jmin (1000, area.getHeight() - 60));
            maximise = area.getWidth() <= 1700;
        }
        else if (! isFullScreen())
        {
            // The saved window may come from a larger monitor that is no longer there.
            const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getBounds())->userArea;
            if (getWidth() > area.getWidth() || getHeight() > area.getHeight())
            {
                centreWithSize (juce::jmin (getWidth(), area.getWidth()), juce::jmin (getHeight(), area.getHeight()));
                maximise = true;
            }
        }
        const auto icon = juce::ImageCache::getFromMemory (BinaryData::icon_png, BinaryData::icon_pngSize);
        setIcon (icon);
        setVisible (true);
        if (maximise) // after the window has settled on screen
            juce::Timer::callAfterDelay (150,
                                         [w = juce::Component::SafePointer<MainWindow> (this)]
                                         {
                                             if (w != nullptr)
                                                 w->setFullScreen (true);
                                         });
        if (auto* p = getPeer())
            p->setIcon (icon);
#if JUCE_WINDOWS
        BOOL dark = TRUE;
        DwmSetWindowAttribute ((HWND) getWindowHandle(), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof (dark));
#endif
        main->applyAppearance();
    }

    void closeButtonPressed() override { main->requestQuit(); }

    // The window itself owns the focus when it is activated, so shortcuts have to be passed down to the content.
    bool keyPressed (const juce::KeyPress& k) override { return ! main->hasKeyboardFocus (true) && main->keyPressed (k); }

    bool keyStateChanged (bool down) override { return ! main->hasKeyboardFocus (true) && main->keyStateChanged (down); }

    MainComponent* main = nullptr;
};

class LoomApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Loom Studio"; }

    const juce::String getApplicationVersion() override { return LOOM_VERSION; }

    static bool scanningPlugin() { return getCommandLineParameterArray()[0] == "--scan-plugin"; }

    bool moreThanOneInstanceAllowed() override { return scanningPlugin(); }

    void initialise (const juce::String& args) override
    {
        if (scanningPlugin())
        {
            // A helper copy with no window that opens one plugin file. If the plugin crashes, only this copy goes down.
#if JUCE_WINDOWS
            SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
            const auto a = getCommandLineParameterArray();
            setApplicationReturnValue (PluginHost::scanChild (a[1].unquoted(), a[2].unquoted()));
            quit();
            return;
        }
        session = std::make_unique<Session>();
        if (args.contains ("--software")) // way back in when a graphics driver shows a blank window
            session->settings().setValue ("renderer", "Software");
        theme::set (session->settings().getValue ("themeBase", "Charcoal"), session->settings().getValue ("themeAccent", "Mint"));
        look = std::make_unique<LoomLook>();
        juce::LookAndFeel::setDefaultLookAndFeel (look.get());
        const auto err = session->openAudio();
        MainComponent::applyScale (*session);
        window = std::make_unique<MainWindow> (*session, *look);
        openArg (args);
        window->main->started();
        if (session->pool.factoryDir() == juce::File())
            session->notify ("Factory sounds were not found. Keep the content folder next to Loom Studio.exe.");
        else if (! session->audioRunning())
            session->notify ("No audio device could be opened. Check Settings. " + err);
    }

    void openArg (const juce::String& a)
    {
        const auto p = a.replace ("--software", "").trim().unquoted();
        const auto f = juce::File::getCurrentWorkingDirectory().getChildFile (p);
        if (p.isNotEmpty() && f.hasFileExtension ("loom;flp;mid;midi"))
            window->main->openAny (f);
    }

    void anotherInstanceStarted (const juce::String& a) override
    {
        if (window)
        {
            window->toFront (true);
            openArg (a);
        }
    }

    void systemRequestedQuit() override
    {
        if (window)
            window->main->requestQuit();
        else
            quit();
    }

    void shutdown() override
    {
        if (window && session)
            session->settings().setValue ("window", window->getWindowStateAsString());
        window.reset();
        session.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        look.reset();
    }

private:
    std::unique_ptr<Session> session;
    std::unique_ptr<LoomLook> look;
    std::unique_ptr<MainWindow> window;
};
}
START_JUCE_APPLICATION (loom::LoomApplication)
