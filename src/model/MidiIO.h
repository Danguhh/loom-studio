#pragma once
#include "Project.h"

namespace loom
{
struct MidiImport
{
    juce::Result status = juce::Result::ok();
    int patternId = 0; // first new pattern
    int channels = 0, patterns = 0;
};

// Adds the file to the project: one channel per part with a fitting instrument, drums on factory sounds. Long files
// become several patterns laid out in the arrangement. With intoChannel set, the notes go to that channel instead.
MidiImport importMidi (Project&, const juce::File&, int intoChannel = 0, int intoPattern = 0);

// One pattern, or the whole arrangement when patternId is 0. Swing, repeats and timing offsets are written out as heard.
juce::Result exportMidi (const Project&, int patternId, const juce::File&);

InstrumentType instrumentForName (const String&); // best stock match for "Grand Piano", "808 Sub" and the like
String drumSampleFor (int gmPitch);
}
