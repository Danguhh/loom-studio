#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
// Pattern selector shared by the Beat and Compose toolbars.
class PatternBar : public Component, private Session::Listener
{
public:
    explicit PatternBar (Session&);

    ~PatternBar() override { s.listeners.remove (this); }

    void resized() override;

    int idealWidth() const { return 196 + 8 + 32 + 32 + 12 + 118; }

    static void duplicate (Session&, bool variation);

private:
    void projectChanged() override;

    void viewChanged() override { projectChanged(); }

    void menu();
    Session& s;
    Dropdown name;
    Btn add { "New pattern", Icon::plus }, dup { "Duplicate pattern", Icon::duplicate };
    NumberBox length;
};
}
