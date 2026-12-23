#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
// The plugins' own windows. They stay in front of the main window and close when their plugin goes away.
class PluginWindows
{
public:
    PluginWindows (Session&, Component& main);
    ~PluginWindows();
    void open (int channelOrEffectId);
    void close (int id);
    void closeAll();
    void stepAside (bool); // hidden while a dialog or the start screen is up, which they would cover
    bool software = false;

private:
    struct Window;
    Session& s;
    Component& main;
    bool aside = false;
    std::map<int, std::unique_ptr<Window>> windows;
};
}
