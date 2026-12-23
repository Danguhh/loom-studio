#include "Widgets.h"

namespace loom
{
static Colour mix (Colour a, Colour b, float t)
{
    return a.interpolatedWith (b, t);
}

Btn::Btn (const String& tip, Icon i) : Button (tip), icon (i)
{
    setTooltip (tip);
    setButtonText ({});
    setWantsKeyboardFocus (false);
    setTitle (tip);
}

Btn::Btn (const String& t, Style s) : Button (t), style (s)
{
    setWantsKeyboardFocus (false);
}

Btn::Btn (Icon i, const String& t, Style s) : Button (t), icon (i), style (s)
{
    setWantsKeyboardFocus (false);
}

int Btn::idealWidth() const
{
    const auto t = getButtonText();
    return (t.isEmpty() ? 0 : GlyphArrangement::getStringWidthInt (theme::font (13, 500), t) + 24)
           + (icon ? (t.isEmpty() ? 32 : 18) : 0);
}

void Btn::paintButton (Graphics& g, bool over, bool down)
{
    auto& t = theme::c();
    const bool on = getToggleState();
    const auto active = onColour ? onColour() : t.accent;
    auto r = getLocalBounds().toFloat();
    if (style == primary)
    {
        g.setColour (down ? t.accent.darker (0.15f) : over ? t.accent.brighter (0.08f) : t.accent);
        g.fillRoundedRectangle (r, 4);
    }
    else if (style == filled || over || down)
    {
        g.setColour (down ? t.hover.brighter (0.05f) : over ? t.hover : t.raised);
        if (style == filled || isEnabled())
            g.fillRoundedRectangle (r, 4);
    }
    auto col = style == primary ? t.onAccent : on ? active : style == plain && ! over ? t.dim : t.text;
    if (! isEnabled())
        col = t.faint.withAlpha (0.45f);
    const auto text = getButtonText();
    if (icon)
    {
        auto ir = text.isEmpty() ? r : r.removeFromLeft (30).translated (2, 0);
        drawIcon (g, *icon, ir.withSizeKeepingCentre (iconSize, iconSize), col);
    }
    if (text.isNotEmpty())
        theme::text (g, text, r.toNearestInt().withTrimmedRight (icon ? 8 : 0), 13, 500, col,
                     icon ? Justification::centredLeft : Justification::centred);
}

void Dropdown::paint (Graphics& g)
{
    auto& t = theme::c();
    auto r = getLocalBounds();
    const bool over = isMouseOver (true) && isEnabled();
    if (! flat || over)
    {
        g.setColour (over ? t.hover : t.raised);
        g.fillRoundedRectangle (r.toFloat(), 4);
    }
    r = r.reduced (flat ? 6 : 10, 0);
    drawIcon (g, Icon::chevronDown, r.removeFromRight (12).toFloat().withSizeKeepingCentre (13, 13), over ? t.text : t.faint);
    r.removeFromRight (4);
    if (dot)
    {
        g.setColour (*dot);
        g.fillRoundedRectangle (r.removeFromLeft (8).toFloat().withSizeKeepingCentre (8, 8), 2);
        r.removeFromLeft (8);
    }
    if (prefix.isNotEmpty())
    {
        const int w = GlyphArrangement::getStringWidthInt (theme::font (size), prefix) + 6;
        theme::text (g, prefix, r.removeFromLeft (w), size, 400, t.faint);
    }
    theme::text (g, text, r, size, 400, isEnabled() ? t.text : t.faint);
}

void showMenu (PopupMenu& m, Component& below, std::function<void (int)> chosen)
{
    m.showMenuAsync (
        PopupMenu::Options().withTargetComponent (below).withMinimumWidth (below.getWidth()).withStandardItemHeight (28),
        [chosen] (int r)
        {
            if (r != 0 && chosen)
                chosen (r);
        });
}

void showMenuAtMouse (PopupMenu& m)
{
    m.showMenuAsync (PopupMenu::Options().withMousePosition().withStandardItemHeight (28));
}

int Segmented::edge (int index) const
{
    const int n = jmax (1, count());
    if (tabStyle || ! icons.empty())
        return index * getWidth() / n;
    float before = 0, total = 0;
    for (int i = 0; i < n; ++i)
    {
        const float w = GlyphArrangement::getStringWidth (theme::font (12.5f, 600), items[i]);
        total += w;
        if (i < index)
            before += w;
    }
    const float pad = ((float) getWidth() - total) / (float) n;
    return roundToInt (before + pad * (float) index);
}

int Segmented::at (int x) const
{
    for (int i = count(); --i > 0;)
        if (x >= edge (i))
            return i;
    return 0;
}

void Segmented::paint (Graphics& g)
{
    auto& t = theme::c();
    const int n = count();
    if (n == 0)
        return;
    auto cell = [&] (int i)
    {
        const int a = edge (i);
        return Rectangle<int> (a, 0, edge (i + 1) - a, getHeight());
    };
    if (! tabStyle)
    {
        g.setColour (t.raised);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
    }
    for (int i = 0; i < n; ++i)
    {
        auto r = cell (i);
        const bool on = i == current;
        if (! tabStyle && on)
        {
            g.setColour (t.hover.brighter (0.06f));
            g.fillRoundedRectangle (r.reduced (2).toFloat(), 3);
        }
        const auto col = on ? t.text : i == hover ? mix (t.dim, t.text, 0.5f) : t.dim;
        if (! icons.empty())
            drawIcon (g, icons[(size_t) i], r.toFloat().withSizeKeepingCentre (16, 16), on ? t.accent : col);
        else
            theme::text (g, items[i], r, tabStyle ? 14.0f : 12.5f, on ? 600 : 500, col, Justification::centred);
        if (tabStyle && on)
        {
            g.setColour (t.accent);
            g.fillRect (r.removeFromBottom (2).reduced (14, 0));
        }
    }
}

void Segmented::mouseDown (const MouseEvent& e)
{
    const int i = at (e.x);
    if (i != current)
    {
        current = i;
        repaint();
        if (onSelect)
            onSelect (i);
    }
}

void Segmented::mouseMove (const MouseEvent& e)
{
    const int i = at (e.x);
    if (i != hover)
    {
        hover = i;
        repaint();
    }
}

//==============================================================================
void Knob::bind (const ParamDef& d, std::function<float()> g, std::function<void (float, int)> s, std::function<int()> ng)
{
    def = d;
    getter = std::move (g);
    setter = std::move (s);
    gestures = std::move (ng);
    shown = getter ? getter() : d.def;
    if (compact)
        setTooltip (def.name);
    repaint();
}

void Knob::paint (Graphics& g)
{
    auto& t = theme::c();
    if (getter)
        shown = getter();
    auto r = getLocalBounds();
    const bool hot = isMouseOver (true) || dragging;
    const auto col = tint.value_or (t.accent);
    if (automated && automated())
    {
        g.setColour (t.accent);
        const float x = compact ? (float) getWidth() - 6 : (float) getWidth() * 0.5f + 21;
        g.fillEllipse (x, compact ? 0.0f : 3.0f, 5, 5);
    }

    if (def.unit == Unit::choice || def.unit == Unit::toggle)
    {
        const bool named = def.name[0] != 0;
        auto label = r.removeFromBottom (named ? 18 : 0);
        auto box = r.withSizeKeepingCentre (jmin (r.getWidth() - 4, 78), 26);
        if (def.unit == Unit::toggle)
        {
            auto sw = box.toFloat().withSizeKeepingCentre (32, 18);
            g.setColour (shown > 0.5f ? col : t.hover);
            g.fillRoundedRectangle (sw, 9);
            g.setColour (shown > 0.5f ? t.onAccent : t.dim);
            g.fillEllipse (shown > 0.5f ? sw.getRight() - 16 : sw.getX() + 2, sw.getY() + 2, 14, 14);
        }
        else
        {
            g.setColour (hot ? t.hover : t.raised);
            g.fillRoundedRectangle (box.toFloat(), 4);
            theme::text (g, def.format (shown), box, 12, 500, t.text, Justification::centred);
        }
        theme::text (g, def.name, label, 11.5f, 400, t.dim, Justification::centred);
        return;
    }

    if (! compact)
    {
        auto label = r.removeFromBottom (18);
        theme::text (g, hot ? def.format (shown) : String (def.name), label.expanded (4, 0), 11.5f, hot ? 500 : 400,
                     hot ? t.text : t.dim, Justification::centred);
    }
    const float s = (float) jmin (r.getWidth(), r.getHeight()) - (compact ? 2.0f : 6.0f);
    const auto b = r.toFloat().withSizeKeepingCentre (s, s);
    const float a0 = -2.35f, a1 = 2.35f, n = def.toNorm (shown), a = a0 + n * (a1 - a0);
    const bool bipolar = def.min < 0 && def.max > 0 && std::abs (def.min + def.max) < 1.0f;
    const float th = compact ? 2.4f : 3.0f;
    Path track, value;
    track.addCentredArc (b.getCentreX(), b.getCentreY(), s * 0.5f - th, s * 0.5f - th, 0, a0, a1, true);
    value.addCentredArc (b.getCentreX(), b.getCentreY(), s * 0.5f - th, s * 0.5f - th, 0, bipolar ? jmin (0.0f, a) : a0,
                         bipolar ? jmax (0.0f, a) : a, true);
    g.setColour (t.hover);
    g.strokePath (track, PathStrokeType (th, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour (isEnabled() ? col.withMultipliedBrightness (hot ? 1.1f : 1.0f) : t.faint);
    g.strokePath (value, PathStrokeType (th, PathStrokeType::curved, PathStrokeType::rounded));
    const auto body = b.reduced (th * 2.6f);
    g.setColour (hot ? t.hover : t.raised);
    g.fillEllipse (body);
    const float len = body.getWidth() * 0.5f;
    g.setColour (t.text);
    g.drawLine (
        { b.getCentre().getPointOnCircumference (len * 0.35f, a), b.getCentre().getPointOnCircumference (len * 0.85f, a) },
        compact ? 1.6f : 2.0f);
}

void Knob::menu()
{
    PopupMenu m;
    Component::SafePointer<Knob> self (this);
    if (def.unit != Unit::choice && def.unit != Unit::toggle)
        m.addItem ("Type a value...",
                   [self]
                   {
                       if (self)
                           self->typeValue();
                   });
    m.addItem ("Reset to " + def.format (def.def),
               [self]
               {
                   if (self && self->setter)
                   {
                       self->setter (self->def.def, 0);
                       self->repaint();
                   }
               });
    if (extraMenu)
        extraMenu (m);
    showMenuAtMouse (m);
}

void Knob::mouseDown (const MouseEvent& e)
{
    if (! getter || ! isEnabled())
        return;
    if (e.mods.isPopupMenu())
    {
        menu();
        return;
    }
    if (def.unit == Unit::toggle)
    {
        setter (getter() > 0.5f ? 0.0f : 1.0f, 0);
        repaint();
        return;
    }
    if (def.unit == Unit::choice)
    {
        PopupMenu m;
        const auto list = def.choiceList();
        Component::SafePointer<Knob> self (this);
        for (int i = (int) def.min; i <= (int) def.max; ++i)
            m.addItem (list[i], true, i == roundToInt (getter()),
                       [self, i]
                       {
                           if (self)
                           {
                               self->setter ((float) i, 0);
                               self->repaint();
                           }
                       });
        showMenu (m, *this);
        return;
    }
    dragging = true;
    dragNorm = def.toNorm (getter());
    gesture = gestures ? gestures() : 0;
    last = e.getPosition();
}

void Knob::mouseDrag (const MouseEvent& e)
{
    if (! dragging)
        return;
    e.source.enableUnboundedMouseMovement (true);
    const auto d = e.getPosition() - last;
    last = e.getPosition();
    dragNorm =
        jlimit (0.0f, 1.0f, dragNorm + (float) (d.x - d.y) * (e.mods.isShiftDown() || e.mods.isCtrlDown() ? 0.0009f : 0.006f));
    setter (def.fromNorm (dragNorm), gesture);
    repaint();
}

void Knob::mouseUp (const MouseEvent& e)
{
    dragging = false;
    e.source.enableUnboundedMouseMovement (false);
    repaint();
}

void Knob::mouseDoubleClick (const MouseEvent& e)
{
    if (setter && ! e.mods.isPopupMenu() && def.unit != Unit::choice && def.unit != Unit::toggle)
    {
        setter (def.def, 0);
        repaint();
    }
}

void Knob::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    // Inside a scrolling panel the wheel belongs to the panel unless Ctrl is held.
    if (! setter || ! e.mods.isCtrlDown() || def.unit == Unit::toggle)
    {
        Component::mouseWheelMove (e, w);
        return;
    }
    const float dir = w.deltaY > 0 ? 1.0f : -1.0f;
    const bool stepped = def.unit == Unit::choice || def.unit == Unit::semitones;
    setter (stepped ? def.clamp (getter() + dir) : def.fromNorm (def.toNorm (getter()) + dir * 0.02f), 0);
    repaint();
}

void Knob::typeValue()
{
    Component::SafePointer<Knob> self (this);
    editText (
        *this, getLocalBounds().removeFromBottom (20), def.format (getter()),
        [self] (const String& s)
        {
            if (self)
            {
                self->setter (self->def.parse (s), 0);
                self->repaint();
            }
        },
        12);
}

//==============================================================================
void NumberBox::paint (Graphics& g)
{
    auto& t = theme::c();
    auto r = getLocalBounds();
    g.setColour (isMouseOver (true) ? t.hover : t.raised);
    g.fillRoundedRectangle (r.toFloat(), 4);
    r = r.reduced (10, 0);
    if (label.isNotEmpty())
    {
        const int w = GlyphArrangement::getStringWidthInt (theme::font (size), label) + 6;
        theme::text (g, label, r.removeFromLeft (w), size, 400, t.faint);
    }
    const double v = get ? get() : 0;
    theme::text (g, format ? format (v) : String (v), r, size, strong ? 600 : 500, t.text,
                 label.isEmpty() ? Justification::centred : Justification::centredRight);
}

void NumberBox::mouseDown (const MouseEvent&)
{
    start = get ? get() : 0;
    gesture = newGesture ? newGesture() : 0;
}

void NumberBox::mouseDrag (const MouseEvent& e)
{
    e.source.enableUnboundedMouseMovement (true);
    const double fine = e.mods.isShiftDown() && step >= 1 && pixelsPerStep > 1 ? 0.1 : 1.0;
    const double v = jlimit (min, max, start + std::round (-e.getDistanceFromDragStartY() / pixelsPerStep) * step * fine);
    if (set && std::abs (v - get()) > 1.0e-9)
    {
        set (v, gesture);
        repaint();
    }
}

void NumberBox::mouseDoubleClick (const MouseEvent&)
{
    Component::SafePointer<NumberBox> self (this);
    editText (
        *this, getLocalBounds(), format ? format (get()) : String (get()),
        [self] (const String& s)
        {
            if (self == nullptr || ! s.containsAnyOf ("0123456789"))
                return;
            self->set (jlimit (self->min, self->max, self->parse ? self->parse (s) : s.getDoubleValue()), 0);
            self->repaint();
        },
        size);
}

void NumberBox::mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w)
{
    if (set)
    {
        set (jlimit (min, max, get() + (w.deltaY > 0 ? step : -step)), 0);
        repaint();
    }
}

//==============================================================================
bool MeterState::push (float l, float r)
{
    bool changed = false;
    const float in[2] { l, r };
    for (int c = 0; c < 2; ++c)
    {
        if (in[c] > 1.0f)
            clip = true;
        const float before = level[c], bh = hold[c];
        level[c] = in[c] > level[c] ? in[c] : level[c] * 0.88f;
        if (level[c] < 1.0e-4f)
            level[c] = 0;
        if (in[c] >= hold[c])
        {
            hold[c] = in[c];
            holdFrames[c] = 60;
        }
        else if (--holdFrames[c] < 0)
        {
            hold[c] *= 0.93f;
            if (hold[c] < 1.0e-4f)
                hold[c] = 0;
        }
        changed |= std::abs (before - level[c]) > 1.0e-5f || bh != hold[c];
    }
    return changed;
}

float meterPosition (float g)
{
    return g <= 1.0e-5f ? 0.0f : dbToPosition (20.0f * std::log10 (g));
}

void drawMeter (Graphics& g, Rectangle<float> r, float level, float hold, bool vertical)
{
    auto& t = theme::c();
    g.setColour (t.window);
    g.fillRect (r);
    auto part = [&] (float a, float b, Colour col)
    {
        if (b <= a)
            return;
        g.setColour (col);
        g.fillRect (vertical
                        ? Rectangle<float> (r.getX(), r.getBottom() - b * r.getHeight(), r.getWidth(), (b - a) * r.getHeight())
                        : Rectangle<float> (r.getX() + a * r.getWidth(), r.getY(), (b - a) * r.getWidth(), r.getHeight()));
    };
    const float p = meterPosition (level), amber = dbToPosition (-6), red = dbToPosition (0);
    part (0, jmin (p, amber), t.accent);
    part (amber, jmin (p, red), t.warn);
    part (red, p, t.record);
    if (const float h = meterPosition (hold); h > 0.01f)
        part (h - (vertical ? 1.5f / r.getHeight() : 1.5f / r.getWidth()), h,
              hold > 1    ? t.record
              : h > amber ? t.warn
                          : t.accent.brighter (0.2f));
}

//==============================================================================
namespace
{
struct InlineEditor : TextEditor
{
    std::function<void (const String&)> done;
    bool finished = false;

    void finish (bool commit)
    {
        if (finished)
            return;
        finished = true;
        const auto t = getText().trim();
        const auto fn = done;
        Component::SafePointer<InlineEditor> self (this);
        MessageManager::callAsync (
            [self]
            {
                if (self)
                {
                    if (auto* p = self->getTopLevelComponent())
                        p->grabKeyboardFocus();
                    delete self.getComponent();
                }
            });
        setVisible (false);
        if (commit && fn && t.isNotEmpty())
            fn (t);
    }
};
}

void editText (Component& parent, Rectangle<int> area, const String& initial, std::function<void (const String&)> done,
               float size)
{
    auto* e = new InlineEditor();
    e->done = std::move (done);
    e->setFont (theme::font (size));
    e->setText (initial, false);
    e->setIndents (6, 0);
    e->setJustification (Justification::centredLeft);
    e->onReturnKey = [e] { e->finish (true); };
    e->onEscapeKey = [e] { e->finish (false); };
    e->onFocusLost = [e] { e->finish (true); };
    e->setBounds (area);
    parent.addAndMakeVisible (e);
    e->selectAll();
    e->grabKeyboardFocus();
}

String shortcutText (const KeyPress& k)
{
    if (! k.isValid())
        return {};
    return k.getTextDescription()
        .replace ("spacebar", "Space")
        .replace ("ctrl", "Ctrl")
        .replace ("shift", "Shift")
        .replace ("alt", "Alt")
        .replace ("delete", "Del")
        .replace (" + ", "+")
        .replace ("return", "Enter")
        .replace ("escape", "Esc");
}
}
