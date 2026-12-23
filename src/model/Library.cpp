#include "Library.h"

namespace loom::library
{
Info describe (const Project& p)
{
    Info i;
    i.readable = true;
    i.name = p.name;
    i.bpm = p.bpm;
    if (p.scale != 0)
        i.key = keyNames()[p.keyRoot] + " " + String (scales()[(size_t) p.scale].name).toLowerCase();
    int end = p.songEnd();
    i.arranged = end > 0;
    if (i.arranged)
    {
        const float rows = (float) juce::jmax (4, (int) p.lanes.size());
        for (auto& c : p.clips)
            for (size_t k = 0; k < p.lanes.size(); ++k)
                if (p.lanes[k].id == c.laneId)
                {
                    auto* pt = p.pattern (c.patternId);
                    i.blocks.push_back ({ (float) c.start / (float) end, (float) k / rows, (float) c.length / (float) end, 1 / rows,
                                          pt != nullptr ? pt->colour : p.lanes[k].colour });
                }
    }
    else
    {
        const Pattern* best = nullptr;
        size_t most = 0;
        for (auto& cow : p.patterns)
        {
            size_t n = 0;
            for (auto& part : cow->parts)
                n += part.notes.size();
            if (best == nullptr || n > most)
            {
                best = &*cow;
                most = n;
            }
        }
        if (best != nullptr && most > 0)
        {
            end = best->length;
            std::vector<const Part*> parts;
            for (auto& c : p.channels)
                if (auto* part = best->part (c.id); part != nullptr && ! part->notes.empty())
                    parts.push_back (part);
            const float rows = (float) juce::jmax (5, (int) parts.size());
            for (size_t k = 0; k < parts.size(); ++k)
            {
                int lo = 127, hi = 0;
                for (auto& n : parts[k]->notes)
                {
                    lo = juce::jmin (lo, n.pitch);
                    hi = juce::jmax (hi, n.pitch);
                }
                const float notes = (float) juce::jmax (1, hi - lo + 1), nh = 1 / rows / juce::jmin (notes, 6.0f);
                const int len = juce::jmax (stepTicks, best->partLength (parts[k]->channelId));
                for (int at = 0; at < end; at += len)
                    for (auto& n : parts[k]->notes)
                        if (n.start < len && at + n.start < end)
                        {
                            const float top = notes > 1 ? (float) (hi - n.pitch) / (notes - 1) * (1 / rows - nh) : 0.0f;
                            i.blocks.push_back ({ (float) (at + n.start) / (float) end, (float) k / rows + top,
                                                  (float) juce::jmin (n.length, end - at - n.start) / (float) end, nh,
                                                  p.channel (parts[k]->channelId)->colour });
                        }
            }
        }
    }
    i.seconds = end * 60.0 / (p.bpm * ppq);
    return i;
}

Info read (const juce::File& f)
{
    Info i;
    juce::var v;
    String error;
    if (juce::JSON::parse (f.loadFileAsString(), v).wasOk())
        if (auto p = Project::fromVar (v, error))
            i = describe (*p);
    i.file = f;
    i.name = f.getFileNameWithoutExtension();
    i.modified = f.getLastModificationTime();
    return i;
}

juce::Array<juce::File> find (const juce::File& folder, const StringArray& extra)
{
    juce::Array<juce::File> out;
    auto add = [&] (const juce::File& f)
    {
        if (f.existsAsFile())
            out.addIfNotAlreadyThere (f);
    };
    if (folder.isDirectory())
    {
        for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.loom"))
            add (f);
        for (auto& d : folder.findChildFiles (juce::File::findDirectories, false))
            if (! d.getFileName().endsWith (" Samples"))
                for (auto& f : d.findChildFiles (juce::File::findFiles, false, "*.loom"))
                    add (f);
    }
    for (auto& e : extra)
        if (juce::File::isAbsolutePath (e))
            add (juce::File (e));
    return out;
}

String safeName (const String& n)
{
    auto s = juce::File::createLegalFileName (n.trim()).trimCharactersAtEnd (". ");
    return s.isEmpty() ? String ("Untitled") : s;
}

static juce::File samplesOf (const juce::File& f)
{
    return f.getSiblingFile (f.getFileNameWithoutExtension() + " Samples");
}

juce::File freeName (const juce::File& folder, const String& name)
{
    const auto base = safeName (name);
    auto f = folder.getChildFile (base + ".loom");
    for (int k = 2; f.exists() || samplesOf (f).exists(); ++k)
        f = folder.getChildFile (base + " " + String (k) + ".loom");
    return f;
}

juce::Result rename (juce::File& file, const String& newName)
{
    const auto to = file.getSiblingFile (safeName (newName) + ".loom");
    if (to.getFileName() == file.getFileName())
        return juce::Result::ok();
    const bool caseOnly = to.getFileName().equalsIgnoreCase (file.getFileName());
    if (! caseOnly && (to.exists() || samplesOf (to).exists()))
        return juce::Result::fail ("There is already a beat called " + to.getFileNameWithoutExtension() + " in this folder.");
    const auto from = samplesOf (file);
    if (from.isDirectory() && ! from.moveFileTo (samplesOf (to)))
        return juce::Result::fail ("The sample folder could not be renamed. Close anything that is using it and try again.");
    if (! file.moveFileTo (to))
    {
        if (samplesOf (to).isDirectory()) // put the samples back, so the project still opens
            samplesOf (to).moveFileTo (from);
        return juce::Result::fail ("The file could not be renamed. It may be read-only or open elsewhere.");
    }
    file = to;
    return juce::Result::ok();
}

juce::Result duplicate (const juce::File& file, juce::File& made)
{
    made = freeName (file.getParentDirectory(), file.getFileNameWithoutExtension() + " copy");
    if (samplesOf (file).isDirectory() && ! samplesOf (file).copyDirectoryTo (samplesOf (made)))
        return juce::Result::fail ("The samples could not be copied. Check the free space on the drive.");
    if (! file.copyFileTo (made))
        return juce::Result::fail ("The file could not be copied.");
    made.setLastModificationTime (juce::Time::getCurrentTime());
    return juce::Result::ok();
}

juce::Result moveToTrash (const juce::File& file)
{
    if (! file.moveToTrash())
        return juce::Result::fail ("The file could not be moved to the Recycle Bin.");
    if (samplesOf (file).isDirectory())
        samplesOf (file).moveToTrash();
    return juce::Result::ok();
}
}
