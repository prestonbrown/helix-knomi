// SPDX-License-Identifier: GPL-3.0-or-later
//
// Semantic versions as the update check needs them: "1.2.3", "v1.2.3", "1.2.3-beta.1",
// "1.2.3+build5". Portable; no firmware dependencies.
#pragma once

#include <cstdint>
#include <string>

namespace knomi {

struct Version {
    uint32_t major = 0, minor = 0, patch = 0;
    std::string pre;  // prerelease tag without the leading '-'; empty for a release
};

// Parses MAJOR.MINOR.PATCH with an optional leading 'v', an optional "-prerelease" and an
// ignored "+build". False on anything else (missing parts, non-digits, empty identifiers).
bool parse_version(const std::string& text, Version* out);

// -1, 0 or 1 by semver precedence: a prerelease sorts before its release
// (0.2.0-beta.1 < 0.2.0), numeric prerelease identifiers compare as numbers and sort before
// alphanumeric ones, and a longer identifier list wins when all shared ones are equal.
int compare_versions(const Version& a, const Version& b);

// True when `latest` and `current` both parse and latest is strictly newer.
bool is_newer(const std::string& latest, const std::string& current);

}  // namespace knomi
