#pragma once
#include "Project.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace loom
{
struct FlpImport
{
    juce::Result status = juce::Result::ok();
    Project project;
    String version;
    StringArray replaced; // "Sytrus -> FM": FL's own synths, played by the closest Loom instrument
    StringArray plugins;  // third-party plugins that were found here; their sound settings are not carried over
    StringArray missing;  // samples that are not on this computer
    int patterns = 0, notes = 0, clips = 0, automations = 0, effects = 0;
};

// Reads the parts of an FL Studio project that mean the same thing in both programs: tempo, channels, samples,
// patterns, the playlist and mixer levels. "installed" is searched for third-party instruments by name.
FlpImport importFlp (const juce::File&, const juce::Array<juce::PluginDescription>& installed = {});
}
