#pragma once
#include "Widgets.h"
#include "../app/Session.h"
#include "../model/Library.h"

namespace loom
{
void drawBeatPicture (Graphics&, const library::Info&, Rectangle<float>);

// The first screen: every beat on this computer with a picture, a preview and the file actions, and a row of
// starting points for a new one. Covers the whole window.
class HomeView : public Component, private Session::Listener, private Timer
{
public:
    explicit HomeView (Session&);
    ~HomeView() override;
    void paint (Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    bool key (const KeyPress&);
    void refresh(); // looks at the disk again

    static File folder (Session&); // where beats are kept

    std::function<void()> onBack, onNew, onOpenOther, onDemo, onSettings;
    std::function<void (int)> onStyle;
    std::function<void (const File&)> onOpen;
    std::function<void (File, String)> onRename;
    std::function<void (File)> onDelete;
    std::function<void (const String&, const String&)> onError;

    void playCard (const File&);
    bool hasProject = false; // something to go back to

private:
    struct Canvas : Component, TooltipClient
    {
        explicit Canvas (HomeView& h) : v (h) {}

        HomeView& v;
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;

        void mouseMove (const MouseEvent& e) override { v.setHover (e.getPosition()); }

        void mouseExit (const MouseEvent&) override { v.setHover ({ -1000, -1000 }); }

        String getTooltip() override;
    };

    struct Card
    {
        library::Info info;
        bool loaded = false, current = false;
    };

    void projectChanged() override {}

    void frame() override;
    void timerCallback() override;
    void layout();
    void setHover (Point<int>);
    void filterCards();
    void cardMenu (const Card&);
    void drawCard (Graphics&, const Card&, Rectangle<int>);
    Rectangle<int> cardArea (int index) const;
    Rectangle<int> styleArea (int index) const;
    static Rectangle<int> playArea (Rectangle<int> card);
    static Rectangle<int> menuArea (Rectangle<int> card);
    int cardAt (Point<int>) const;
    int styleAt (Point<int>) const; // 0 = empty beat, then the styles

    Session& s;
    Btn back { Icon::chevronLeft, "Back", Btn::filled }, openOther { Icon::folder, "Open file...", Btn::filled },
        settings { "Settings", Icon::sliders };
    TextEditor search;
    Dropdown sort;
    Viewport viewport;
    Canvas canvas { *this };
    std::vector<Card> cards;
    std::vector<int> shown;
    std::map<String, library::Info> known; // by path
    int columns = 4, cardW = 260, cardH = 208, left = 48, gridTop = 0, sortBy = 0, generation = 0, pending = 0;
    Point<int> hover { -1000, -1000 }, downAt;
    File playing;
    float playLine = 0;
    bool wasAuditioning = false;
    ThreadPool reader { ThreadPoolOptions {}.withNumberOfThreads (1).withThreadName ("Beat list") };
};

// Asks for a name; used for the first save and for renaming.
class NamePanel : public Component
{
public:
    NamePanel (const String& title, const String& note, const String& initial, const String& button,
               std::function<void (const String&)> done, std::function<void()> close,
               std::pair<String, std::function<void()>> other = {});
    void paint (Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;

private:
    String title, note;
    TextEditor name;
    Btn ok, cancel { "Cancel", Btn::filled }, extra;
};
}
