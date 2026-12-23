#pragma once
#include "Project.h"
#include <set>

// Musical operations on a list of notes. Each works on the selected ids, or on every
// note when the selection is empty, and never touches anything else.
namespace loom::tools
{
using Notes = std::vector<Note>;
using Ids = std::set<int>;

struct ChordType
{
    const char* name;
    std::vector<int> intervals;
}; // empty = built from the scale

const std::vector<ChordType>& chordTypes();
std::vector<int> chordPitches (int root, int type, int keyRoot, int scale);

void quantise (Notes&, const Ids&, int grid, float strength);
void humanise (Notes&, const Ids&, float amount, juce::Random&);
void strum (Notes&, const Ids&, int ticksPerNote, bool down);
void legato (Notes&, const Ids&, int patternLength);
void invert (Notes&, const Ids&, bool up);
void transpose (Notes&, const Ids&, int semitones);
void transposeInScale (Notes&, const Ids&, int degrees, int keyRoot, int scale);
void snapToKey (Notes&, const Ids&, int keyRoot, int scale);
void reverse (Notes&, const Ids&);
enum class Arp
{
    up,
    down,
    upDown,
    random
};
void arpeggiate (Notes&, const Ids&, int rate, Arp, const std::function<int()>& newId, juce::Random&);
void split (Notes&, const Ids&, int tick, const std::function<int()>& newId);
void merge (Notes&, const Ids&);
void vary (Notes&, const Ids&, int keyRoot, int scale, juce::Random&);
}
