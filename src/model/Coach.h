#pragma once
#include "Starters.h"

// The helper: looks at the notes, instruments, mix and arrangement of the current beat and proposes concrete,
// editable additions. It is a set of music rules that runs on this computer; no network and no language model.
namespace loom::coach
{
enum class Role
{
    kick,
    snare,
    hat,
    perc,
    bass,
    chords,
    melody,
    pad,
    sample,
    texture,
    none
};

Role roleOf (const Project&, const Channel&, const Part* = nullptr);

enum class Area
{
    drums,
    music,
    song,
    mix
};

struct Suggestion
{
    String id; // stable per kind, so a variation can be asked for again
    Area area;
    String title, why;
    std::function<void (Project&)> apply; // edits a copy for the preview or the real project
    bool playSong = false;                // preview in song mode
    int from = 0;                         // where to start the preview, ticks
    bool varies = false;                  // "another idea" gives something different
};

// style: index into write::styles(), or -1 to guess. variation changes the ideas that vary.
std::vector<Suggestion> suggest (const Project&, int patternId, int style, int variation);
}
