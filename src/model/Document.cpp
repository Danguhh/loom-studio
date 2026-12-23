#include "Document.h"

namespace loom
{
Document::Document (SamplePool& s) : samples (s)
{
    current = Project::createDefault();
}

void Document::changed()
{
    dirty = recoveryDirty = true;
    if (onChange)
        onChange();
}

void Document::edit (const String& name, const std::function<void (Project&)>& fn, int gesture)
{
    if (gesture == 0 || gesture != lastGesture)
    {
        undoStack.push_back ({ name, current });
        if (undoStack.size() > maxUndo)
            undoStack.pop_front();
    }
    lastGesture = gesture;
    redoStack.clear();
    fn (current);
    changed();
}

void Document::undo()
{
    if (! canUndo())
        return;
    auto s = std::move (undoStack.back());
    undoStack.pop_back();
    redoStack.push_back ({ s.name, std::move (current) });
    current = std::move (s.state);
    lastGesture = 0;
    changed();
}

void Document::redo()
{
    if (! canRedo())
        return;
    auto s = std::move (redoStack.back());
    redoStack.pop_back();
    undoStack.push_back ({ s.name, std::move (current) });
    current = std::move (s.state);
    lastGesture = 0;
    changed();
}

void Document::reset (Project p, bool unsaved)
{
    current = std::move (p);
    undoStack.clear();
    redoStack.clear();
    currentFile = juce::File();
    lastGesture = 0;
    dirty = recoveryDirty = unsaved;
    if (onChange)
        onChange();
}

template <typename Fn>
static void forEachRef (Project& p, Fn&& fn)
{
    for (auto& c : p.channels)
        fn (c.sample);
    for (auto& c : p.clips)
        fn (c.sample);
}

static juce::Result writeAtomically (const juce::File& f, const String& text)
{
    f.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (f);
    if (! temp.getFile().replaceWithText (text, false, false, "\n") || ! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not write " + f.getFullPathName()
                                   + ". Check that the folder exists and is not read-only.");
    return juce::Result::ok();
}

juce::Result Document::save (const juce::File& target)
{
    if (beforeWrite)
        beforeWrite (current);
    const auto f = target.withFileExtension ("loom");
    const auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + " Samples");

    // Collect imported audio beside the project so it survives moved or deleted originals.
    std::map<String, String> remap;
    String failed;
    forEachRef (current,
                [&] (String& ref)
                {
                    if (ref.isEmpty() || ref.startsWith ("factory:") || remap.count (ref))
                        return;
                    const juce::File src (ref);
                    if (! src.existsAsFile() || src.getParentDirectory() == dir)
                        return;
                    if (! dir.createDirectory())
                    {
                        failed = dir.getFullPathName();
                        return;
                    }
                    auto dst = dir.getChildFile (src.getFileName());
                    if (dst.existsAsFile() && ! dst.hasIdenticalContentTo (src))
                        dst = dst.getNonexistentSibling();
                    if (dst.existsAsFile() || src.copyFileTo (dst))
                        remap[ref] = dst.getFullPathName();
                    else
                        failed = dst.getFullPathName();
                });
    if (failed.isNotEmpty())
        return juce::Result::fail ("Could not copy samples to " + failed);

    Project toWrite = current;
    toWrite.name = f.getFileNameWithoutExtension();
    forEachRef (toWrite,
                [&] (String& ref)
                {
                    if (auto it = remap.find (ref); it != remap.end())
                        ref = it->second;
                    if (juce::File::isAbsolutePath (ref) && juce::File (ref).getParentDirectory() == dir)
                        ref = "project:" + juce::File (ref).getFileName();
                });
    if (auto r = writeAtomically (f, juce::JSON::toString (toWrite.toVar(), true)); r.failed())
        return r;

    if (! remap.empty())
    {
        auto fix = [&] (Project& p)
        {
            forEachRef (p,
                        [&] (String& ref)
                        {
                            if (auto it = remap.find (ref); it != remap.end())
                                ref = it->second;
                        });
        };
        fix (current);
        for (auto& s : undoStack)
            fix (s.state);
        for (auto& s : redoStack)
            fix (s.state);
    }
    current.name = toWrite.name;
    currentFile = f;
    dirty = recoveryDirty = false;
    if (onChange)
        onChange();
    return juce::Result::ok();
}

juce::Result Document::load (const juce::File& f)
{
    juce::var v;
    if (! f.existsAsFile())
        return juce::Result::fail ("The file " + f.getFullPathName() + " does not exist.");
    if (auto r = juce::JSON::parse (f.loadFileAsString(), v); r.failed())
        return juce::Result::fail ("The project file could not be read. " + r.getErrorMessage());
    String error;
    auto p = Project::fromVar (v, error);
    if (! p)
        return juce::Result::fail (error);

    const auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + " Samples");
    forEachRef (*p,
                [&] (String& ref)
                {
                    if (ref.startsWith ("project:"))
                        ref = dir.getChildFile (ref.fromFirstOccurrenceOf (":", false, false)).getFullPathName();
                });
    p->name = f.getFileNameWithoutExtension();
    reset (std::move (*p));
    currentFile = f;
    if (onChange)
        onChange();
    return juce::Result::ok();
}

StringArray Document::missingSamples() const
{
    StringArray out;
    auto copy = current;
    forEachRef (copy,
                [&] (String& ref)
                {
                    if (ref.isNotEmpty() && samples.get (ref) == nullptr)
                        out.addIfNotAlreadyThere (ref);
                });
    return out;
}

void Document::writeRecovery (const juce::File& dir)
{
    if (! recoveryDirty || ! dir.createDirectory())
        return;
    if (beforeWrite)
        beforeWrite (current);
    auto v = current.toVar();
    v.getDynamicObject()->setProperty ("recoveredFrom", currentFile.getFullPathName());
    if (writeAtomically (dir.getChildFile ("recovery.loom"), juce::JSON::toString (v, true)).wasOk())
        recoveryDirty = false;
}

bool Document::hasRecovery (const juce::File& dir)
{
    return dir.getChildFile ("recovery.loom").existsAsFile();
}

void Document::clearRecovery (const juce::File& dir)
{
    dir.getChildFile ("recovery.loom").deleteFile();
}

bool Document::restoreRecovery (const juce::File& dir)
{
    juce::var v;
    if (juce::JSON::parse (dir.getChildFile ("recovery.loom").loadFileAsString(), v).failed())
        return false;
    String error;
    auto p = Project::fromVar (v, error);
    if (! p)
        return false;
    const auto from = v["recoveredFrom"].toString();
    reset (std::move (*p));
    if (juce::File::isAbsolutePath (from))
        currentFile = juce::File (from);
    dirty = recoveryDirty = true;
    return true;
}
}
