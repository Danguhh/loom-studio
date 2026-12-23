#pragma once
#include "Project.h"

// Rule-based writing: drum grooves, chords, bass lines and melodies that fit what is already there.
// Used by the style starters on the home screen and by the helper's suggestions.
namespace loom::write
{
using Notes = std::vector<Note>;

struct Style
{
    const char* name;
    const char* blurb;
    int bpmLow, bpmHigh;
    float swing;
    int scale;
    std::vector<const char*> kick, snare, hat, open, perc; // 32 steps, 1..9 = velocity
    const char *kickRef, *snareRef, *hatRef, *openRef, *percRef;
    float rolls; // chance of a hat roll per bar
    InstrumentType bass;
    int bassPreset;
    InstrumentType chords;
    int chordPreset;
    InstrumentType lead;
    int leadPreset;
    enum ChordFeel
    {
        held,
        pushed,
        stabs
    } feel;
};

const std::vector<Style>& styles();
int styleFor (const Project&, int patternId); // best guess from tempo and kick pattern

struct Progression
{
    const char* mood;
    std::vector<int> degrees; // one chord per entry, spread over the length
    int size;                 // notes per chord
    bool minor;
};

const std::vector<Progression>& progressions();
bool isMinorScale (int scale);
int chordScale (int scale); // a seven-note scale to build chords from

struct Chord
{
    int start = 0, length = 0, root = 0; // root is a pitch class
    std::vector<int> pitches;
};

std::vector<Chord> chordsFor (const Progression&, int key, int scale, int length);
std::vector<Chord> findChords (const Notes&, int length); // reads chords from any notes
int chordRoot (const std::vector<int>& pitches);

struct KeyGuess
{
    int root = 0, scale = 2;
    bool sure = false;
};

KeyGuess guessKey (const Project&);

using NewId = std::function<int()>;
Notes grid (const char* steps, int length, int pitch, const NewId&);
Notes playChords (const std::vector<Chord>&, Style::ChordFeel, const NewId&, juce::Random&);
Notes bassLine (const std::vector<Chord>&, const std::vector<int>& kicks, bool slides, const NewId&, juce::Random&);
Notes melody (const std::vector<Chord>&, int key, int scale, int length, const NewId&, juce::Random&);
Notes hats (const Style&, int length, int pitch, const NewId&, juce::Random&);

Project createStarter (int style, juce::Random&);

int reverbBus (Project&); // finds or makes the reverb return
void tuneFor (Project&, int channelId); // sensible level, low cut and send for a new melodic channel
void arrangeSong (Project&, int patternId); // splits a pattern into layers and lays out a full song
}
