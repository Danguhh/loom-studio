#pragma once
#include "Widgets.h"
#include "../app/Session.h"

namespace loom
{
inline void addAutomateItem (PopupMenu& m, Session& s, const ParamRef& ref, const String& label = {})
{
    const bool has = s.project().automation (ref) != nullptr;
    m.addItem (label.isNotEmpty() ? label : has ? String ("Show automation") : String ("Automate in the song"), true, label.isNotEmpty() && has,
               [&s, ref] { s.automate (ref); });
}

// Connects a knob to anything automation can reach, so every knob records, follows and shows automation the same way.
inline void bindParam (Knob& k, Session& s, const ParamRef& ref, const ParamDef& def)
{
    k.bind (
        def, [&s, ref] { return s.reading (ref); },
        [&s, ref, name = String (def.name)] (float v, int g) { s.turn (ref, v, name, g); }, [&s] { return s.doc.newGesture(); });
    k.automated = [&s, ref] { return s.automated (ref); };
    k.extraMenu = [&s, ref] (PopupMenu& m) { addAutomateItem (m, s, ref); };
}

// Controls of a hosted plugin, for picking one to automate.
inline void addPluginParams (PopupMenu& m, Session& s, ParamRef::Kind kind, int id)
{
    auto* u = s.plugins->live (s.project(), id);
    if (u == nullptr)
        return;
    const int last = u->lastTouched, n = u->numParams();
    if (last >= 0 && last < n)
        addAutomateItem (m, s, { kind, id, last }, "Automate " + u->paramName (last));
    PopupMenu all;
    constexpr int page = 40; // some plugins have thousands of controls
    for (int from = 0; from < n; from += page)
    {
        PopupMenu part;
        for (int i = from; i < jmin (n, from + page); ++i)
            if (const auto name = u->paramName (i).trim(); name.isNotEmpty())
                addAutomateItem (n > page ? part : all, s, { kind, id, i }, name);
        if (n > page && part.getNumItems() > 0)
            all.addSubMenu (u->paramName (from) + " ...", part);
    }
    m.addSubMenu ("Automate a control", all, all.getNumItems() > 0);
}
}
