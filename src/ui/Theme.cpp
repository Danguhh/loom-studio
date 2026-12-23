#include "Theme.h"
#include "BinaryData.h"

namespace loom
{
namespace theme
{
static Palette current;

static Typeface::Ptr face (int weight)
{
    static Typeface::Ptr f[3] = { Typeface::createSystemTypefaceFor (BinaryData::Inter400_ttf, BinaryData::Inter400_ttfSize),
                                  Typeface::createSystemTypefaceFor (BinaryData::Inter500_ttf, BinaryData::Inter500_ttfSize),
                                  Typeface::createSystemTypefaceFor (BinaryData::Inter600_ttf, BinaryData::Inter600_ttfSize) };
    return f[weight >= 600 ? 2 : weight >= 500 ? 1 : 0];
}

const Palette& c()
{
    return current;
}

StringArray bases()
{
    return { "Charcoal", "Ink", "Slate" };
}

StringArray accents()
{
    return { "Mint", "Teal", "Sky", "Amber", "Rose" };
}

void set (const String& base, const String& accent)
{
    Palette p;
    if (base == "Ink")
    {
        p.window = Colour (0xff0e0f11);
        p.panel = Colour (0xff141618);
        p.raised = Colour (0xff1d2023);
        p.hover = Colour (0xff272b2f);
        p.line = Colour (0xff23272a);
        p.grid = Colour (0xff1e2124);
    }
    else if (base == "Slate")
    {
        p.window = Colour (0xff1c2126);
        p.panel = Colour (0xff232930);
        p.raised = Colour (0xff2e353d);
        p.hover = Colour (0xff39414b);
        p.line = Colour (0xff353d46);
        p.grid = Colour (0xff2b3239);
    }
    else
    {
        p.window = Colour (0xff141618);
        p.panel = Colour (0xff1b1e21);
        p.raised = Colour (0xff262a2e);
        p.hover = Colour (0xff30353a);
        p.line = Colour (0xff2b2f34);
        p.grid = Colour (0xff23272b);
    }
    p.text = Colour (0xffe6e9eb);
    p.dim = Colour (0xffa3abb1);
    p.faint = Colour (0xff747d84);
    p.accent = accent == "Teal"    ? Colour (0xff3fb8b4)
               : accent == "Sky"   ? Colour (0xff6db3e8)
               : accent == "Amber" ? Colour (0xffe3b25f)
               : accent == "Rose"  ? Colour (0xffdf8aa6)
                                   : Colour (0xff66d3b4);
    p.onAccent = Colour (0xff0f1a17);
    p.record = Colour (0xffe8655c);
    p.warn = Colour (0xffe6b35a);
    current = p;
}

static const uint32 trackColours[] = { 0xff5fc2a8, 0xff6ea3d8, 0xffd9aa5c, 0xffd8836c, 0xff9f8cd6,
                                       0xffd17d9f, 0xffa3bd68, 0xff5fb6c6, 0xffc0a184, 0xff8a9bb0 };

Colour track (int i)
{
    return Colour (trackColours[((i % 10) + 10) % 10]);
}

int trackCount()
{
    return 10;
}

Font font (float size, int weight)
{
    return Font (FontOptions (face (weight)).withHeight (size * 1.21f));
}

void text (Graphics& g, const String& s, Rectangle<int> r, float size, int weight, Colour col, Justification j)
{
    g.setColour (col);
    g.setFont (font (size, weight));
    g.drawText (s, r, j, true);
}
}

//==============================================================================
static Path stroke (const Path& p, float w = 1.5f)
{
    Path out;
    PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (out, p, {}, 8.0f);
    return out;
}

static Path lines (std::initializer_list<std::initializer_list<Point<float>>> polys)
{
    Path p;
    for (auto& poly : polys)
    {
        bool first = true;
        for (auto pt : poly)
        {
            if (first)
                p.startNewSubPath (pt);
            else
                p.lineTo (pt);
            first = false;
        }
    }
    return p;
}

Path iconPath (Icon i)
{
    Path p;
    switch (i)
    {
    case Icon::play:
        p.addTriangle (4.5f, 2.5f, 4.5f, 13.5f, 13.5f, 8.0f);
        return p;
    case Icon::stop:
        p.addRoundedRectangle (3.5f, 3.5f, 9, 9, 1);
        return p;
    case Icon::record:
        p.addEllipse (3, 3, 10, 10);
        return p;
    case Icon::loop:
        p.startNewSubPath (3, 8);
        p.lineTo (3, 7);
        p.quadraticTo (3, 4.5f, 5.5f, 4.5f);
        p.lineTo (12, 4.5f);
        p.startNewSubPath (10, 2.3f);
        p.lineTo (12.3f, 4.5f);
        p.lineTo (10, 6.7f);
        p.startNewSubPath (13, 8);
        p.lineTo (13, 9);
        p.quadraticTo (13, 11.5f, 10.5f, 11.5f);
        p.lineTo (4, 11.5f);
        p.startNewSubPath (6, 9.3f);
        p.lineTo (3.7f, 11.5f);
        p.lineTo (6, 13.7f);
        return stroke (p);
    case Icon::metronome:
        return stroke (lines ({ { { 5.5f, 2.5f }, { 10.5f, 2.5f }, { 13, 13.5f }, { 3, 13.5f }, { 5.5f, 2.5f } },
                                { { 8, 10.5f }, { 12.5f, 4 } },
                                { { 4, 10.5f }, { 12, 10.5f } } }),
                       1.4f);
    case Icon::undo:
        p.startNewSubPath (6, 3);
        p.lineTo (3, 6);
        p.lineTo (6, 9);
        p.startNewSubPath (3.2f, 6);
        p.lineTo (9.5f, 6);
        p.quadraticTo (13, 6, 13, 9.5f);
        p.quadraticTo (13, 13, 9.5f, 13);
        p.lineTo (6.5f, 13);
        return stroke (p);
    case Icon::redo:
        p = iconPath (Icon::undo);
        p.applyTransform (AffineTransform::scale (-1, 1).translated (16, 0));
        return p;
    case Icon::search:
        p.addEllipse (2.8f, 2.8f, 7.8f, 7.8f);
        p.startNewSubPath (9.6f, 9.6f);
        p.lineTo (13.3f, 13.3f);
        return stroke (p);
    case Icon::menu:
        return stroke (lines (
            { { { 2.5f, 4.5f }, { 13.5f, 4.5f } }, { { 2.5f, 8 }, { 13.5f, 8 } }, { { 2.5f, 11.5f }, { 13.5f, 11.5f } } }));
    case Icon::plus:
        return stroke (lines ({ { { 8, 3.2f }, { 8, 12.8f } }, { { 3.2f, 8 }, { 12.8f, 8 } } }));
    case Icon::close:
        return stroke (lines ({ { { 4.2f, 4.2f }, { 11.8f, 11.8f } }, { { 11.8f, 4.2f }, { 4.2f, 11.8f } } }));
    case Icon::chevronDown:
        return stroke (lines ({ { { 4.5f, 6.4f }, { 8, 9.9f }, { 11.5f, 6.4f } } }));
    case Icon::chevronLeft:
        return stroke (lines ({ { { 9.7f, 4.5f }, { 6.2f, 8 }, { 9.7f, 11.5f } } }));
    case Icon::chevronRight:
        return stroke (lines ({ { { 6.3f, 4.5f }, { 9.8f, 8 }, { 6.3f, 11.5f } } }));
    case Icon::folder:
        return stroke (lines ({ { { 2.5f, 12.5f },
                                  { 2.5f, 3.8f },
                                  { 6.3f, 3.8f },
                                  { 7.8f, 5.5f },
                                  { 13.5f, 5.5f },
                                  { 13.5f, 12.5f },
                                  { 2.5f, 12.5f } } }),
                       1.3f);
    case Icon::wave:
        return stroke (lines ({ { { 2.5f, 7 }, { 2.5f, 9 } },
                                { { 5.2f, 4.5f }, { 5.2f, 11.5f } },
                                { { 8, 2.8f }, { 8, 13.2f } },
                                { { 10.8f, 5.3f }, { 10.8f, 10.7f } },
                                { { 13.5f, 7 }, { 13.5f, 9 } } }),
                       1.4f);
    case Icon::keys:
        p.addRoundedRectangle (2.3f, 3.3f, 11.4f, 9.4f, 1);
        p.startNewSubPath (6.1f, 12.7f);
        p.lineTo (6.1f, 3.3f);
        p.startNewSubPath (9.9f, 12.7f);
        p.lineTo (9.9f, 3.3f);
        return stroke (p, 1.3f);
    case Icon::pattern:
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 3; ++x)
                p.addRoundedRectangle (2.4f + (float) x * 4.0f, 4.2f + (float) y * 4.2f, 3.0f, 3.2f, 0.7f);
        return p;
    case Icon::pencil:
        return stroke (lines ({ { { 3, 13 }, { 3.6f, 10.2f }, { 10.8f, 3 }, { 13, 5.2f }, { 5.8f, 12.4f }, { 3, 13 } } }), 1.3f);
    case Icon::pointer:
        return stroke (lines ({ { { 4, 2.8f },
                                  { 4, 12.2f },
                                  { 6.6f, 9.8f },
                                  { 8.4f, 13.4f },
                                  { 10.2f, 12.6f },
                                  { 8.4f, 9.1f },
                                  { 12, 9 },
                                  { 4, 2.8f } } }),
                       1.2f);
    case Icon::ghost:
        p.addRoundedRectangle (2.5f, 3.2f, 7, 3.6f, 1);
        p.addRoundedRectangle (6.5f, 9.2f, 7, 3.6f, 1);
        return stroke (p, 1.2f);
    case Icon::power:
        p.addCentredArc (8, 8.6f, 4.9f, 4.9f, 0, 0.7f, MathConstants<float>::twoPi - 0.7f, true);
        p.startNewSubPath (8, 2.6f);
        p.lineTo (8, 7.8f);
        return stroke (p);
    case Icon::panelLeft:
        p.addRoundedRectangle (2.3f, 3.3f, 11.4f, 9.4f, 1);
        p.startNewSubPath (6.3f, 3.3f);
        p.lineTo (6.3f, 12.7f);
        return stroke (p, 1.3f);
    case Icon::panelBottom:
        p.addRoundedRectangle (2.3f, 3.3f, 11.4f, 9.4f, 1);
        p.startNewSubPath (2.3f, 9.3f);
        p.lineTo (13.7f, 9.3f);
        return stroke (p, 1.3f);
    case Icon::duplicate:
        p.addRoundedRectangle (2.8f, 5.3f, 7.9f, 7.9f, 1);
        p.startNewSubPath (5.6f, 2.8f);
        p.lineTo (12.2f, 2.8f);
        p.quadraticTo (13.2f, 2.8f, 13.2f, 3.8f);
        p.lineTo (13.2f, 10.4f);
        return stroke (p, 1.3f);
    case Icon::more:
        for (float x : { 3.6f, 8.0f, 12.4f })
            p.addEllipse (x - 1.2f, 6.8f, 2.4f, 2.4f);
        return p;
    case Icon::keyboard:
        p.addRoundedRectangle (1.8f, 4, 12.4f, 8, 1);
        p.addPath (lines ({ { { 4.3f, 6.7f }, { 4.4f, 6.7f } },
                            { { 6.8f, 6.7f }, { 6.9f, 6.7f } },
                            { { 9.2f, 6.7f }, { 9.3f, 6.7f } },
                            { { 11.7f, 6.7f }, { 11.8f, 6.7f } },
                            { { 5.5f, 9.6f }, { 10.5f, 9.6f } } }));
        return stroke (p, 1.3f);
    case Icon::scissors:
        p.addEllipse (2.6f, 9.4f, 3.6f, 3.6f);
        p.addEllipse (9.8f, 9.4f, 3.6f, 3.6f);
        p.addPath (lines ({ { { 5.6f, 9.8f }, { 11, 2.8f } }, { { 10.4f, 9.8f }, { 5, 2.8f } } }));
        return stroke (p, 1.3f);
    case Icon::detach:
        return stroke (lines ({ { { 7, 3.2f }, { 3, 3.2f }, { 3, 13 }, { 12.8f, 13 }, { 12.8f, 9 } },
                                { { 9.5f, 2.8f }, { 13.2f, 2.8f }, { 13.2f, 6.5f } },
                                { { 13, 3 }, { 7.6f, 8.4f } } }),
                       1.3f);
    case Icon::home:
        return stroke (lines ({ { { 2.4f, 7.8f }, { 8, 2.8f }, { 13.6f, 7.8f } },
                                { { 4, 6.6f }, { 4, 13 }, { 6.6f, 13 }, { 6.6f, 9.4f }, { 9.4f, 9.4f }, { 9.4f, 13 }, { 12, 13 },
                                  { 12, 6.6f } } }),
                       1.4f);
    case Icon::bulb:
        p.addCentredArc (8, 6.6f, 4.2f, 4.2f, 0, -MathConstants<float>::pi * 0.8f, MathConstants<float>::pi * 0.8f, true);
        p.lineTo (10, 11.4f);
        p.lineTo (6, 11.4f);
        p.closeSubPath();
        p.startNewSubPath (6.6f, 13.6f);
        p.lineTo (9.4f, 13.6f);
        return stroke (p, 1.4f);
    case Icon::ear:
        p.addCentredArc (8, 8.4f, 5.2f, 5.2f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
        p.addRoundedRectangle (2.2f, 8.4f, 2.6f, 4.6f, 1);
        p.addRoundedRectangle (11.2f, 8.4f, 2.6f, 4.6f, 1);
        return stroke (p, 1.4f);
    case Icon::sliders:
        p.addPath (lines ({ { { 2.5f, 5 }, { 13.5f, 5 } }, { { 2.5f, 11 }, { 13.5f, 11 } } }));
        p.startNewSubPath (10, 3.2f);
        p.lineTo (10, 6.8f);
        p.startNewSubPath (6, 9.2f);
        p.lineTo (6, 12.8f);
        return stroke (p, 1.5f);
    case Icon::refresh:
        p.addCentredArc (8, 8, 5, 5, 0, 1.9f, MathConstants<float>::twoPi + 0.9f, true);
        p.startNewSubPath (12.6f, 1.9f);
        p.lineTo (12.3f, 5.2f);
        p.lineTo (9.0f, 4.9f);
        return stroke (p, 1.4f);
    }
    return p;
}

void drawIcon (Graphics& g, Icon i, Rectangle<float> r, Colour col, bool)
{
    const float s = jmin (r.getWidth(), r.getHeight()) / 16.0f;
    g.setColour (col);
    g.fillPath (iconPath (i), AffineTransform::scale (s).translated (r.getCentreX() - 8 * s, r.getCentreY() - 8 * s));
}

//==============================================================================
LoomLook::LoomLook()
{
    refresh();
}

void LoomLook::useRenderer (Component& window, bool software)
{
    if (auto* p = window.getPeer())
    {
        const auto names = p->getAvailableRenderingEngines();
        for (int i = 0; i < names.size(); ++i)
            if (names[i].containsIgnoreCase ("software") == software)
            {
                p->setCurrentRenderingEngine (i);
                break;
            }
    }
}

void LoomLook::refresh()
{
    auto& t = theme::c();
    setColour (PopupMenu::backgroundColourId, t.raised);
    setColour (PopupMenu::textColourId, t.text);
    setColour (TextEditor::textColourId, t.text);
    setColour (TextEditor::backgroundColourId, t.window);
    setColour (TextEditor::highlightColourId, t.accent.withAlpha (0.3f));
    setColour (TextEditor::highlightedTextColourId, t.text);
    setColour (TextEditor::outlineColourId, t.line);
    setColour (TextEditor::focusedOutlineColourId, t.accent);
    setColour (CaretComponent::caretColourId, t.accent);
    setColour (ResizableWindow::backgroundColourId, t.window);
    setColour (TooltipWindow::textColourId, t.text);
}

Typeface::Ptr LoomLook::getTypefaceForFont (const Font& f)
{
    return f.getTypefaceName() == Font::getDefaultSansSerifFontName() ? theme::font (13).getTypefacePtr()
                                                                      : LookAndFeel_V4::getTypefaceForFont (f);
}

void LoomLook::drawPopupMenuBackgroundWithOptions (Graphics& g, int w, int h, const PopupMenu::Options&)
{
    g.fillAll (theme::c().raised);
    g.setColour (theme::c().hover);
    g.drawRect (0, 0, w, h, 1);
}

void LoomLook::getIdealPopupMenuItemSizeWithOptions (const String& t, bool sep, int, int& w, int& h, const PopupMenu::Options&)
{
    if (sep)
    {
        w = 50;
        h = 9;
        return;
    }
    h = 28;
    w = GlyphArrangement::getStringWidthInt (theme::font (13), t) + 76;
}

void LoomLook::drawPopupMenuItemWithOptions (Graphics& g, const Rectangle<int>& area, bool hot, const PopupMenu::Item& item,
                                             const PopupMenu::Options&)
{
    auto& t = theme::c();
    if (item.isSeparator)
    {
        g.setColour (t.hover);
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 1));
        return;
    }
    if (hot && item.isEnabled)
    {
        g.setColour (t.hover);
        g.fillRoundedRectangle (area.reduced (5, 1).toFloat(), 3);
    }
    auto r = area.reduced (14, 0);
    auto tick = r.removeFromLeft (18);
    if (item.isTicked)
    {
        g.setColour (t.accent);
        g.fillEllipse (tick.toFloat().withSizeKeepingCentre (6, 6).translated (-4, 0));
    }
    if (item.subMenu != nullptr)
        drawIcon (g, Icon::chevronRight, r.removeFromRight (14).toFloat(), t.dim);
    else if (item.shortcutKeyDescription.isNotEmpty())
        theme::text (g, item.shortcutKeyDescription, r, 11.5f, 400, t.faint, Justification::centredRight);
    const auto col = item.colour != Colour() ? item.colour : t.text;
    theme::text (g, item.text, r, 13, 400, item.isEnabled ? col : t.faint);
}

void LoomLook::drawPopupMenuSectionHeaderWithOptions (Graphics& g, const Rectangle<int>& a, const String& s,
                                                      const PopupMenu::Options&)
{
    theme::text (g, s, a.reduced (14, 0), 11.5f, 500, theme::c().faint);
}

static TextLayout tip (const String& s, Colour col)
{
    AttributedString a;
    a.setJustification (Justification::centredLeft);
    a.append (s, theme::font (12), col);
    TextLayout l;
    l.createLayoutWithBalancedLineLengths (a, 300);
    return l;
}

Rectangle<int> LoomLook::getTooltipBounds (const String& s, Point<int> p, Rectangle<int> area)
{
    const auto l = tip (s, theme::c().text);
    const int w = (int) std::ceil (l.getWidth()) + 18, h = (int) std::ceil (l.getHeight()) + 12;
    return Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 10 : p.x + 14, p.y > area.getCentreY() ? p.y - h - 8 : p.y + 18, w,
                           h)
        .constrainedWithin (area);
}

void LoomLook::drawTooltip (Graphics& g, const String& s, int w, int h)
{
    g.fillAll (theme::c().raised);
    g.setColour (theme::c().hover.brighter (0.1f));
    g.drawRect (0, 0, w, h, 1);
    tip (s, theme::c().text).draw (g, { 9.0f, 6.0f, (float) w - 14, (float) h - 12 });
}

void LoomLook::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over,
                              bool down)
{
    Rectangle<float> r = vertical ? Rectangle<float> ((float) x + 3, (float) start, (float) w - 6, (float) size)
                                  : Rectangle<float> ((float) start, (float) y + 3, (float) size, (float) h - 6);
    g.setColour (theme::c().hover.brighter (down ? 0.3f : over ? 0.18f : 0.05f));
    g.fillRoundedRectangle (r, 2);
}

void LoomLook::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& e)
{
    g.setColour (e.findColour (TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 3);
}

void LoomLook::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& e)
{
    g.setColour (e.hasKeyboardFocus (true) ? theme::c().accent.withAlpha (0.7f) : theme::c().line);
    g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 3, 1);
}
}
