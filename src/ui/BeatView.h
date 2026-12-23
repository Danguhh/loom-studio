#pragma once
#include "PatternBar.h"

namespace loom
{
// Channel rack and step sequencer. Steps are a view of the pattern's notes, so anything
// entered here appears in the piano roll and the other way round.
class BeatView : public Component, private Session::Listener, public DragAndDropTarget, public FileDragAndDropTarget
{
public:
    explicit BeatView (Session&);
    ~BeatView() override;
    void paint (Graphics&) override;
    void resized() override;

    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        const auto t = d.description.toString();
        return t.startsWith ("sample|") || t.startsWith ("inst|") || t.startsWith ("plugin|");
    }

    void itemDragMove (const SourceDetails& d) override { setDrop (d.localPosition.y); }

    void itemDragExit (const SourceDetails&) override { setDrop (-1000); }

    void itemDropped (const SourceDetails&) override;

    bool isInterestedInFileDrag (const StringArray& f) override { return anyAudio (s, f); }

    void fileDragMove (const StringArray&, int, int y) override { setDrop (y); }

    void fileDragExit (const StringArray&) override { setDrop (-1000); }

    void filesDropped (const StringArray&, int, int y) override;
    std::function<void()> openPianoRoll;
    bool key (const KeyPress&);

private:
    struct Rack : Component, TooltipClient
    {
        explicit Rack (BeatView& b) : v (b) {}

        BeatView& v;

        enum Mode
        {
            none,
            paintOn,
            paintOff,
            volume,
            reorder
        } mode = none;

        int gesture = 0, activeRow = -1, lastStep = -1;
        float startValue = 0;
        Point<int> hover { -1, -1 };
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void mouseUp (const MouseEvent&) override;
        void mouseDoubleClick (const MouseEvent&) override;

        void mouseMove (const MouseEvent& e) override
        {
            hover = e.getPosition();
            repaint();
        }

        void mouseExit (const MouseEvent&) override
        {
            hover = { -1, -1 };
            repaint();
        }

        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;
        String getTooltip() override;
    };

    struct Lane : Component, SettableTooltipClient
    {
        explicit Lane (BeatView& b) : v (b) {}

        BeatView& v;
        int gesture = 0;
        void paint (Graphics&) override;
        void mouseDown (const MouseEvent&) override;
        void mouseDrag (const MouseEvent&) override;
        void apply (Point<int>, bool reset);
    };

    static constexpr int headW = 292, addRowH = 44;
    int rowH = 46;
    void projectChanged() override;

    void viewChanged() override { projectChanged(); }

    void frame() override;
    void layoutSteps();
    void setDrop (int y);

    int rowAt (int y) const { return y < 0 ? -1 : y / rowH; }

    int stepX (int step) const { return headW + step * stepW + step / 4 * 6 - scroll; }

    int stepAt (int x) const;
    int steps() const;
    bool melodic (const Channel&) const;
    const Note* noteAt (int channelId, int step) const;
    void setStep (int channelId, int step, bool on, int gesture);
    void channelMenu (int row);
    void drop (const String& type, const String& a, const String& b, int y);

    Session& s;
    PatternBar patterns;
    NumberBox swing;
    Btn detail { Icon::sliders, "Step detail", Btn::plain };
    Segmented laneMode;
    Viewport viewport;
    Rack rack { *this };
    Lane lane { *this };
    ScrollBar hbar { false };
    int stepW = 40, scroll = 0, playStep = -1, dropRow = -1;
    std::vector<float> lights;
    std::vector<uint32> hits;

    struct BarListener : ScrollBar::Listener
    {
        BeatView& v;

        explicit BarListener (BeatView& b) : v (b) {}

        void scrollBarMoved (ScrollBar*, double x) override
        {
            v.scroll = roundToInt (x);
            v.repaint();
        }
    } barListener { *this };
};
}
