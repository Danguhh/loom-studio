#pragma once
#include "Theme.h"
#include "../model/Params.h"

namespace loom
{
// Flat button showing an icon, text, or both. Never takes keyboard focus.
class Btn : public Button
{
public:
    enum Style
    {
        plain,
        filled,
        primary
    };

    explicit Btn (const String& tip, Icon i);
    explicit Btn (const String& text, Style s = filled);
    Btn (Icon i, const String& text, Style s = filled);
    void paintButton (Graphics&, bool, bool) override;
    int idealWidth() const;

    Btn& toggles (bool b = true)
    {
        setClickingTogglesState (b);
        return *this;
    }

    void setIcon (Icon i)
    {
        icon = i;
        repaint();
    }

    std::function<Colour()> onColour;
    float iconSize = 16;

private:
    std::optional<Icon> icon;
    Style style = plain;
};

// Text plus chevron; clicking calls onOpen, which usually shows a menu.
class Dropdown : public Component, public SettableTooltipClient
{
public:
    Dropdown() { setRepaintsOnMouseActivity (true); }

    void setText (const String& t, std::optional<Colour> dotColour = {})
    {
        if (t != text || dotColour != dot)
        {
            text = t;
            dot = dotColour;
            repaint();
        }
    }

    const String& getText() const { return text; }

    void paint (Graphics&) override;

    void mouseDown (const MouseEvent&) override
    {
        if (onOpen && isEnabled())
            onOpen();
    }

    std::function<void()> onOpen;
    bool flat = false;
    float size = 13;
    String prefix;

private:
    String text;
    std::optional<Colour> dot;
};

void showMenu (PopupMenu&, Component& below, std::function<void (int)> chosen = {});
void showMenuAtMouse (PopupMenu&);

class Segmented : public Component, public SettableTooltipClient
{
public:
    void setItems (const StringArray& s, bool tabs = false)
    {
        items = s;
        tabStyle = tabs;
        repaint();
    }

    void setIcons (std::vector<Icon> v, StringArray t)
    {
        icons = std::move (v);
        tips = std::move (t);
        repaint();
    }

    void select (int i)
    {
        if (i != current)
        {
            current = i;
            repaint();
        }
    }

    int selected() const { return current; }

    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseMove (const MouseEvent&) override;

    void mouseExit (const MouseEvent&) override
    {
        hover = -1;
        repaint();
    }

    String getTooltip() override
    {
        return isPositiveAndBelow (hover, tips.size()) ? tips[hover] : SettableTooltipClient::getTooltip();
    }

    std::function<void (int)> onSelect;
    StringArray tips;

private:
    int count() const { return icons.empty() ? items.size() : (int) icons.size(); }

    int at (int x) const;
    int edge (int index) const; // left edge of a segment; labels share out the width by their length

    StringArray items;
    std::vector<Icon> icons;
    int current = 0, hover = -1;
    bool tabStyle = false;
};

// Rotary control bound to getters and setters. Double-click resets, right-click has the rest.
class Knob : public Component, public SettableTooltipClient
{
public:
    Knob() { setRepaintsOnMouseActivity (true); }

    void bind (const ParamDef& d, std::function<float()> get, std::function<void (float, int gesture)> set,
               std::function<int()> newGesture);
    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;
    void mouseDoubleClick (const MouseEvent&) override;
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;

    void refresh()
    {
        const float v = getter ? getter() : 0;
        if (v != shown)
        {
            shown = v;
            repaint();
        }
    }

    bool compact = false; // dial only, no label
    std::function<bool()> automated;            // marks the knob with a dot
    std::function<void (PopupMenu&)> extraMenu; // more items for the right-click menu
    std::optional<Colour> tint;

private:
    void typeValue();
    void menu();
    ParamDef def {};
    std::function<float()> getter;
    std::function<void (float, int)> setter;
    std::function<int()> gestures;
    float shown = 0, dragNorm = 0;
    int gesture = 0;
    bool dragging = false;
    Point<int> last;
    std::unique_ptr<TextEditor> editor;
};

// Number that is dragged vertically or typed after a double-click.
class NumberBox : public Component, public SettableTooltipClient
{
public:
    NumberBox() { setRepaintsOnMouseActivity (true); }

    std::function<double()> get;
    std::function<void (double, int gesture)> set;
    std::function<int()> newGesture;
    std::function<String (double)> format;
    std::function<double (const String&)> parse;
    double min = 0, max = 1, step = 1, pixelsPerStep = 4;
    float size = 13;
    String label;
    bool strong = false;
    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;

    void mouseUp (const MouseEvent& e) override { e.source.enableUnboundedMouseMovement (false); }

    void mouseDoubleClick (const MouseEvent&) override;
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails&) override;

private:
    double start = 0;
    int gesture = 0;
    std::unique_ptr<TextEditor> editor;
};

class Splitter : public Component
{
public:
    explicit Splitter (bool vertical) : isVertical (vertical)
    {
        setMouseCursor (vertical ? MouseCursor::LeftRightResizeCursor : MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (theme::c().window);
        if (isMouseOverOrDragging())
        {
            g.setColour (theme::c().accent.withAlpha (0.6f));
            g.fillRect (isVertical ? getLocalBounds().withSizeKeepingCentre (2, getHeight())
                                   : getLocalBounds().withSizeKeepingCentre (getWidth(), 2));
        }
    }

    void mouseDown (const MouseEvent&) override
    {
        if (begin)
            base = begin();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (moved)
            moved (base + (isVertical ? e.getDistanceFromDragStartX() : e.getDistanceFromDragStartY()));
    }

    std::function<int()> begin;
    std::function<void (int)> moved;

private:
    bool isVertical;
    int base = 0;
};

// Peak meter with ballistics; call push() once per frame.
struct MeterState
{
    float level[2] {}, hold[2] {};
    int holdFrames[2] {};
    bool clip = false;
    bool push (float l, float r); // returns true when a redraw is needed
};

float meterPosition (float gain); // 0..1 on the shared fader/meter scale
void drawMeter (Graphics&, Rectangle<float>, float level, float hold, bool vertical);

// Inline text editing on top of any component.
void editText (Component& parent, Rectangle<int> area, const String& initial, std::function<void (const String&)> done,
               float size = 13);

String shortcutText (const KeyPress&);
}
