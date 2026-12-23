#pragma once
#include "PatternBar.h"
#include "../model/NoteTools.h"

namespace loom
{
void fillSnapMenu (PopupMenu&, Session&);
String snapName (int ticks);

// Piano roll with composition tools.
class ComposeView : public Component, private Session::Listener
{
public:
    explicit ComposeView (Session&);
    ~ComposeView() override;
    void paint (Graphics&) override;
    void resized() override;
    bool key (const KeyPress&);
    void centreOnNotes();

private:
    struct Roll : Component, TooltipClient
    {
        explicit Roll (ComposeView& c) : v (c) {}

        ComposeView& v;

        enum Mode
        {
            none,
            move,
            resize,
            marquee,
            erase,
            pan,
            laneEdit,
            keysPlay,
            seek,
            setEnd,
            laneSize
        } mode = none;

        std::vector<Note> origin;
        Point<int> downAt, panFrom;
        int gesture = 0, playing = -1, grabbed = 0;
        bool copied = false;
        Rectangle<int> box;
        int hoverPitch = -1;
        tools::Ids before;
        Point<int> hover;
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseMove (const MouseEvent&) override;

        void mouseExit (const MouseEvent&) override
        {
            hoverPitch = -1;
            repaint();
        }

        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;
        void mouseMagnify (const MouseEvent&, float) override;
        void playKey (int pitch, float vel);
        void laneApply (const MouseEvent&);
        void eraseAt (Point<int>);

        String getTooltip() override { return {}; }
    };

    static constexpr int keysW = 68, rulerH = 28;
    void projectChanged() override;
    void viewChanged() override;
    void frame() override;
    const std::vector<Note>* notes() const;
    void editNotes (const String& name, const std::function<void (Project&, std::vector<Note>&)>&, int gesture = 0);

    double xOf (double tick) const { return keysW + tick * ppt - scrollX; }

    double tickAt (double x) const { return (x - keysW + scrollX) / ppt; }

    double yOf (int pitch) const { return rulerH + (127 - pitch) * rowH - scrollY; }

    int pitchAt (double y) const { return jlimit (0, 127, 127 - (int) std::floor ((y - rulerH + scrollY) / rowH)); }

    int snapped (double t, bool off = false) const;

    int gridH() const { return roll.getHeight() - laneH - rulerH; }

    const Note* hit (Point<int>, bool* edge = nullptr) const;
    void clampScroll();
    void zoom (double fx, double fy, Point<int> about);
    void toolsMenu();
    void keyMenu();
    void updateBars();

    int length() const
    {
        auto* p = s.pattern();
        return p != nullptr ? p->partLength (s.channelId) : ppq * 4;
    }

    void paste();
    void copy();

    Session& s;
    PatternBar patterns;
    Dropdown channelBox, snapBox, keyBox, chordBox;
    Segmented tool, laneMode;
    Btn ghost { "Show the other channels' notes", Icon::ghost }, toolsButton { "Tools", Btn::filled };
    Roll roll { *this };
    ScrollBar hbar { false }, vbar { true };
    double ppt = 0.11, rowH = 18, scrollX = 0, scrollY = 0, headX = -1;
    int framedChannel = -1, framedPattern = -1; // what the view was last centred on
    int laneH = 116, chord = 0, lastLen = ppq / 2;
    float lastVel = 0.8f;
    bool lockScale = false, ghosts = true, placed = false, autoFit = true;
    tools::Ids sel;
    static inline std::vector<Note> clipboard;

    struct Bars : ScrollBar::Listener
    {
        ComposeView& v;

        explicit Bars (ComposeView& c) : v (c) {}

        void scrollBarMoved (ScrollBar* b, double x) override
        {
            (b->isVertical() ? v.scrollY : v.scrollX) = x;
            v.roll.repaint();
        }
    } bars { *this };
};
}
