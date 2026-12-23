#pragma once
#include "Widgets.h"
#include "../app/Session.h"
#include "../model/AudioTools.h"
#include <set>

namespace loom
{
// Song timeline: any mix of pattern and audio clips on any track.
class ArrangeView : public Component, private Session::Listener, public DragAndDropTarget, public FileDragAndDropTarget
{
public:
    explicit ArrangeView (Session&);
    ~ArrangeView() override;
    void paint (Graphics&) override;
    void resized() override;
    bool key (const KeyPress&);
    void fit();
    std::function<void()> openPattern;

    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        const auto t = d.description.toString();
        return t.startsWith ("sample|") || t.startsWith ("pattern|");
    }

    void itemDragMove (const SourceDetails& d) override { showDrop (d.localPosition); }

    void itemDragExit (const SourceDetails&) override
    {
        dropAt.reset();
        canvas.repaint();
    }

    void itemDropped (const SourceDetails&) override;

    bool isInterestedInFileDrag (const StringArray& f) override { return anyAudio (s, f); }

    void fileDragMove (const StringArray&, int x, int y) override { showDrop ({ x, y }); }

    void fileDragExit (const StringArray&) override
    {
        dropAt.reset();
        canvas.repaint();
    }

    void filesDropped (const StringArray&, int, int) override;

private:
    struct Canvas : Component, TooltipClient
    {
        explicit Canvas (ArrangeView& a) : v (a) {}

        ArrangeView& v;

        enum Mode
        {
            none,
            move,
            trimL,
            trimR,
            fadeIn,
            fadeOut,
            marquee,
            erase,
            pan,
            seek,
            loop,
            resizeLane,
            reorder,
            marker,
            paintClips,
            point,
            bend,
            erasePoints
        } mode = none;

        std::vector<Clip> origin;
        Point<int> downAt, panFrom;
        int gesture = 0, grabbed = 0, lastPaint = -1, pointIndex = -1;
        AutoPoint held;
        bool copied = false;
        Rectangle<int> box;
        std::set<int> before;
        Point<int> hover { -1, -1 };
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseMove (const MouseEvent&) override;

        void mouseExit (const MouseEvent&) override
        {
            hover = { -1, -1 };
            repaint();
        }

        void mouseDoubleClick (const MouseEvent&) override;
        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;
        void mouseMagnify (const MouseEvent&, float f) override;
        String getTooltip() override;
        void drawClip (Graphics&, const Clip&, Rectangle<float>, bool selected);
        void drawAutomation (Graphics&, const Lane&, Rectangle<int>);
        void drawTake (Graphics&);
        void lineDown (const MouseEvent&, int lane);
        void lineDrag (const MouseEvent&);
    };

    struct Hit
    {
        const Clip* clip = nullptr;
        int zone = 0;
    }; // 0 body, 1 left, 2 right, 3 fade in, 4 fade out

    static constexpr int headW = 208, markerH = 22, rulerH = 26, topH = markerH + rulerH;
    void projectChanged() override;
    void viewChanged() override;
    void frame() override;

    double xOf (double t) const { return headW + t * ppt - scrollX; }

    double tickAt (double x) const { return (x - headW + scrollX) / ppt; }

    int laneY (int i) const;
    int laneAt (int y) const;
    int clipLane (int index) const; // the lane there, or the nearest one that holds clips, or 0
    int pointAt (int lane, Point<int>) const;
    static Rectangle<float> lineArea (Rectangle<int> lane) { return lane.toFloat().reduced (0, 7); } // where 0..1 is drawn
    int snapTicks() const;
    int snapped (double t, bool off = false) const;
    Rectangle<float> clipRect (const Clip&) const;
    Hit hit (Point<int>) const;
    void clampScroll();
    void zoom (double, int x);
    using EachClip = std::function<void (const String&, std::function<void (Project&, Clip&)>)>;
    void stretchMenu (PopupMenu&, const Clip&, const EachClip&);
    std::map<String, std::pair<double, audio::Key>> found; // likely tempo and key per sample
    void clipMenu (int id);
    void laneMenu (int index);
    void rulerMenu (int tick);
    void showDrop (Point<int>);
    void split (std::set<int> ids, int tick);
    void drop (const String& type, const String& value, Point<int>);
    int contentH() const;
    Session& s;
    Segmented tool;
    Dropdown snapBox, patternBox;
    Btn addTrack { Icon::plus, "Track", Btn::filled }, fitButton { "Fit", Btn::plain };
    Canvas canvas { *this };
    ScrollBar hbar { false }, vbar { true };
    double ppt = 0.02, scrollX = 0, scrollY = 0, headX = -1;
    int gridSnap = ppq * 4;
    bool autoFit = true; // keeps the whole song in view until the user zooms
    std::set<int> sel;
    std::optional<Point<int>> dropAt;
    MeterState input;
    double lastHead = 0, passStart = 0, shownHead = 0;
    static inline std::vector<Clip> clipboard;

    struct Bars : ScrollBar::Listener
    {
        ArrangeView& v;

        explicit Bars (ArrangeView& a) : v (a) {}

        void scrollBarMoved (ScrollBar* b, double x) override
        {
            (b->isVertical() ? v.scrollY : v.scrollX) = x;
            v.canvas.repaint();
        }
    } bars { *this };
};
}
