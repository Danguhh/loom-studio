#include "PluginWindow.h"
#include "ParamBinding.h"
#if JUCE_WINDOWS
    #include <windows.h>
#endif

namespace loom
{
static constexpr int barH = 40;

struct PluginWindows::Window : DocumentWindow
{
    struct Content : Component, Timer
    {
        Content (Session& x, int i, PluginUnit& u, ParamRef::Kind k) : s (x), id (i), kind (k)
        {
            auto& p = u.instance();
            if (p.hasEditor())
                editor.reset (p.createEditorIfNeeded());
            if (editor == nullptr)
                editor = std::make_unique<GenericAudioProcessorEditor> (p);
            addAndMakeVisible (*editor);
            addAndMakeVisible (automate);
            automate.setTooltip ("Draws a line for the control you moved last, in Arrange");
            automate.onClick = [this]
            {
                if (last >= 0)
                    s.automate ({ kind, id, last });
            };
            automate.setEnabled (false);
            fit();
            startTimerHz (8);
        }

        void fit() { setSize (jmax (300, editor->getWidth()), editor->getHeight() + barH); }

        void resized() override { editor->setTopLeftPosition ((getWidth() - editor->getWidth()) / 2, barH); }

        void childBoundsChanged (Component* c) override // plugins may resize themselves
        {
            if (c == editor.get())
                fit();
            layoutBar();
        }

        void layoutBar() { automate.setBounds (getWidth() - automate.idealWidth() - 8, 6, automate.idealWidth(), barH - 12); }

        void timerCallback() override
        {
            auto* u = s.plugins->live (s.project(), id);
            if (u == nullptr || u->lastTouched == last)
                return;
            last = u->lastTouched;
            name = u->paramName (last);
            automate.setEnabled (true);
            automate.setButtonText ("Automate " + (name.length() > 28 ? name.substring (0, 26) + "..." : name));
            layoutBar();
        }

        void parentSizeChanged() override { layoutBar(); }

        void paint (Graphics& g) override
        {
            auto& t = theme::c();
            g.fillAll (t.panel);
            const auto& p = s.project();
            auto* c = p.channel (id);
            const auto place = c != nullptr ? c->name : p.track (p.trackOfEffect (id)) != nullptr ? p.track (p.trackOfEffect (id))->name : String();
            theme::text (g, place, { 14, 0, jmax (0, automate.getX() - 22), barH }, 13, 500, t.dim);
        }

        Session& s;
        int id, last = -1;
        ParamRef::Kind kind;
        String name;
        std::unique_ptr<AudioProcessorEditor> editor;
        Btn automate { "Automate", Btn::filled };
    };

    Window (PluginWindows& o, int i, PluginUnit& u, const String& title, ParamRef::Kind k)
        : DocumentWindow (title, theme::c().panel, closeButton | minimiseButton), owner (o), id (i)
    {
        setUsingNativeTitleBar (true);
        auto c = std::make_unique<Content> (o.s, i, u, k);
        c->layoutBar();
        setResizable (false, false);
        setContentOwned (c.release(), true);
        const auto area = Desktop::getInstance().getDisplays().getDisplayForRect (o.main.getScreenBounds())->userArea;
        const auto m = o.main.getScreenBounds();
        const int shift = (int) o.windows.size() % 6 * 28;
        setBounds (juce::Rectangle<int> (getWidth(), getHeight()).withCentre (m.getCentre().translated (shift, shift)).constrainedWithin (area));
#if JUCE_WINDOWS
        // Owned by the main window: in front of it, but not in front of other programs.
        if (auto* top = o.main.getTopLevelComponent())
            SetWindowLongPtrW ((HWND) getWindowHandle(), GWLP_HWNDPARENT, (LONG_PTR) top->getWindowHandle());
#endif
        setVisible (true);
        LoomLook::useRenderer (*this, o.software);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        MessageManager::callAsync ([&o = owner, i = id, ok = Component::SafePointer<Window> (this)]
                                   {
                                       if (ok)
                                           o.close (i);
                                   });
    }

    bool keyPressed (const KeyPress& k) override { return owner.main.keyPressed (k); } // Space still plays

    bool keyStateChanged (bool down) override { return owner.main.keyStateChanged (down); }

    PluginWindows& owner;
    int id;
};

PluginWindows::PluginWindows (Session& x, Component& m) : s (x), main (m)
{
    s.plugins->onClosing = [this] (int id) { close (id); };
    s.openPlugin = [this] (int id) { open (id); };
}

PluginWindows::~PluginWindows()
{
    s.plugins->onClosing = {};
    s.openPlugin = {};
    closeAll();
}

void PluginWindows::open (int id)
{
    if (auto it = windows.find (id); it != windows.end())
    {
        it->second->setMinimised (false);
        it->second->toFront (true);
        return;
    }
    auto* u = s.plugins->live (s.project(), id);
    if (u == nullptr)
    {
        if (s.notify)
            s.notify ("This plugin is not available. It may not be installed on this computer.");
        return;
    }
    auto& p = s.project();
    auto* c = p.channel (id);
    auto* e = p.effect (id);
    const auto title = c != nullptr ? c->plugin.name : e != nullptr ? e->plugin.name : String();
    windows[id] = std::make_unique<Window> (*this, id, *u, title, c != nullptr ? ParamRef::channelParam : ParamRef::effectParam);
}

void PluginWindows::close (int id)
{
    windows.erase (id);
}

void PluginWindows::stepAside (bool b)
{
    if (std::exchange (aside, b) != b)
        for (auto& [id, w] : windows)
            w->setVisible (! b);
}

void PluginWindows::closeAll()
{
    windows.clear();
}
}
