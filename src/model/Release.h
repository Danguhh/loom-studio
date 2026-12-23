#pragma once
#include "Project.h"
#include <optional>

namespace loom
{
// One version in CHANGELOG.md: "## 0.3.1 - 2026-12-23" followed by "- " lines.
struct Release
{
    String version, date;
    StringArray changes;
};

std::vector<Release> parseChangelog (const String&);
bool newerVersion (const String& a, const String& b); // a is newer than b

// What the update page offers. The setup file sits next to the feed, so a feed cannot send anyone elsewhere.
struct UpdateFeed
{
    String version, file, sha256;
    juce::int64 size = 0;
    std::vector<Release> releases;

    static std::optional<UpdateFeed> parse (const String& json); // nothing if any part of it is wrong
};
}
