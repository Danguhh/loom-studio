#pragma once
#include "Project.h"

// Finds the beats shown on the home screen and does the file work for them.
namespace loom::library
{
struct Info
{
    juce::File file;
    String name, key;
    juce::Time modified;
    double bpm = 0, seconds = 0; // seconds: song length, or the longest pattern when nothing is arranged
    bool arranged = false, readable = false;

    struct Block
    {
        float x, y, w, h; // 0..1 inside the thumbnail
        int colour;
    };

    std::vector<Block> blocks;
};

Info read (const juce::File&);
Info describe (const Project&); // the same picture for a project in memory

// Every .loom file in the folder (and its direct subfolders) plus the extra files, without duplicates.
juce::Array<juce::File> find (const juce::File& folder, const StringArray& extra);

String safeName (const String&);
juce::File freeName (const juce::File& folder, const String& name); // "Beat", "Beat 2", ...
juce::Result rename (juce::File& file, const String& newName);       // moves the sample folder too
juce::Result duplicate (const juce::File&, juce::File& made);
juce::Result moveToTrash (const juce::File&);
}
