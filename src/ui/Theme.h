#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace loom
{
using namespace juce;

struct Palette
{
    Colour window, panel, raised, hover, line, grid, text, dim, faint, accent, onAccent, record, warn;
};

namespace theme
{
const Palette& c();
void set (const String& base, const String& accent);
StringArray bases();
StringArray accents();
Colour track (int index); // consistent track colours
int trackCount();
Font font (float size, int weight = 400); // size is the em size in pixels
void text (Graphics&, const String&, Rectangle<int>, float size, int weight, Colour, Justification = Justification::centredLeft);
}

enum class Icon
{
    play,
    stop,
    record,
    loop,
    metronome,
    undo,
    redo,
    search,
    menu,
    plus,
    close,
    chevronDown,
    chevronLeft,
    chevronRight,
    folder,
    wave,
    keys,
    pattern,
    pencil,
    pointer,
    ghost,
    power,
    panelLeft,
    panelBottom,
    duplicate,
    more,
    keyboard,
    scissors,
    detach,
    home,
    bulb,
    ear,
    sliders,
    refresh
};
Path iconPath (Icon); // drawn on a 16 x 16 grid
void drawIcon (Graphics&, Icon, Rectangle<float>, Colour, bool forceFill = false);

class LoomLook : public LookAndFeel_V4
{
public:
    LoomLook();
    void refresh();
    Typeface::Ptr getTypefaceForFont (const Font&) override;
    void drawPopupMenuBackgroundWithOptions (Graphics&, int, int, const PopupMenu::Options&) override;
    void drawPopupMenuItemWithOptions (Graphics&, const Rectangle<int>&, bool, const PopupMenu::Item&,
                                       const PopupMenu::Options&) override;
    void drawPopupMenuSectionHeaderWithOptions (Graphics&, const Rectangle<int>&, const String&,
                                                const PopupMenu::Options&) override;
    void getIdealPopupMenuItemSizeWithOptions (const String&, bool, int, int&, int&, const PopupMenu::Options&) override;

    int getPopupMenuBorderSizeWithOptions (const PopupMenu::Options&) override { return 6; }

    Rectangle<int> getTooltipBounds (const String&, Point<int>, Rectangle<int>) override;
    void drawTooltip (Graphics&, const String&, int, int) override;
    void drawScrollbar (Graphics&, ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;

    int getDefaultScrollbarWidth() override { return 10; }

    void drawTextEditorOutline (Graphics&, int, int, TextEditor&) override;
    void fillTextEditorBackground (Graphics&, int, int, TextEditor&) override;

    int getMenuWindowFlags() override { return 0; }

    // Menus are windows of their own, so they need the same renderer as the main window.
    static void useRenderer (Component& window, bool software);
    void preparePopupMenuWindow (Component& c) override { useRenderer (c, softwareRendering); }

    bool softwareRendering = false;
};
}
