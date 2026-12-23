#pragma once
#include "Project.h"
#include "Samples.h"
#include <functional>
#include <deque>

namespace loom
{
// Owns the project, its undo history and its files. All access is on the message thread.
class Document
{
public:
    explicit Document (SamplePool&);

    const Project& project() const { return current; }

    // Applies an undoable change. Successive edits that share a non-zero gesture id
    // (one mouse drag, one knob movement) collapse into a single undo step.
    void edit (const String& name, const std::function<void (Project&)>& fn, int gesture = 0);

    int newGesture() { return ++gestureCounter; }

    bool canUndo() const { return ! undoStack.empty(); }

    bool canRedo() const { return ! redoStack.empty(); }

    String undoName() const { return canUndo() ? undoStack.back().name : String(); }

    String redoName() const { return canRedo() ? redoStack.back().name : String(); }

    void undo();
    void redo();

    void reset (Project, bool unsaved = false); // unsaved: ask before it is thrown away

    juce::File file() const { return currentFile; }

    bool isDirty() const { return dirty; }

    juce::Result save (const juce::File&); // copies imported samples next to the project
    juce::Result load (const juce::File&);
    StringArray missingSamples() const;

    void writeRecovery (const juce::File& dir); // cheap no-op when nothing changed
    bool restoreRecovery (const juce::File& dir);
    static void clearRecovery (const juce::File& dir);
    static bool hasRecovery (const juce::File& dir);

    std::function<void()> onChange;
    std::function<void (Project&)> beforeWrite; // brings in what lives outside the project, such as plugin settings

    void touch() // something outside the undo history changed
    {
        dirty = recoveryDirty = true;
    }

    SamplePool& samples;

private:
    struct Step
    {
        String name;
        Project state;
    };

    void changed();
    Project current;
    std::deque<Step> undoStack, redoStack;
    juce::File currentFile;
    bool dirty = false, recoveryDirty = false;
    int gestureCounter = 0, lastGesture = 0;
    static constexpr size_t maxUndo = 300;
};
}
