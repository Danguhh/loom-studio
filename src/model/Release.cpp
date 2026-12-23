#include "Release.h"

namespace loom
{
std::vector<Release> parseChangelog (const String& text)
{
    std::vector<Release> v;
    for (auto& l : StringArray::fromLines (text))
    {
        if (l.startsWith ("## "))
            v.push_back ({ l.substring (3).upToFirstOccurrenceOf (" - ", false, false).trim(), l.fromFirstOccurrenceOf (" - ", false, false).trim(), {} });
        else if (l.startsWith ("- ") && ! v.empty())
            v.back().changes.add (l.substring (2).trim());
    }
    return v;
}

static std::optional<std::array<int, 3>> versionParts (const String& s)
{
    const auto t = StringArray::fromTokens (s, ".", "");
    if (t.size() != 3)
        return {};
    std::array<int, 3> n {};
    for (int i = 0; i < 3; ++i)
    {
        if (t[i].isEmpty() || t[i].length() > 6 || ! t[i].containsOnly ("0123456789"))
            return {};
        n[(size_t) i] = t[i].getIntValue();
    }
    return n;
}

bool newerVersion (const String& a, const String& b)
{
    const auto x = versionParts (a), y = versionParts (b);
    return x && y && *x > *y;
}

std::optional<UpdateFeed> UpdateFeed::parse (const String& json)
{
    const auto j = juce::JSON::parse (json);
    UpdateFeed f { j["version"].toString(), j["file"].toString(), j["sha256"].toString().toLowerCase(), (juce::int64) j["size"],
                   parseChangelog (j["changelog"].toString()) };
    if (! versionParts (f.version) || f.file != "LoomStudio-" + f.version + "-setup.exe" || f.sha256.length() != 64
        || ! f.sha256.containsOnly ("0123456789abcdef") || f.size <= 0 || f.size > 1 << 29)
        return {};
    return f;
}
}
