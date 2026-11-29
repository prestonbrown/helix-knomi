// SPDX-License-Identifier: GPL-3.0-or-later
//
// The update manifest published at <base>/knomi/<channel>/manifest.json:
//   {"version":"0.2.0","tag":"v0.2.0","notes":"...","published_at":"2026-12-01T00:00:00Z",
//    "assets":{"knomi2":{"url":"https://...","sha256":"<64 hex>","size":1234567}}}
// Portable; the firmware's updater fetches the text, this turns it into a checked struct.
#pragma once

#include <cstdint>
#include <string>

namespace knomi {

constexpr const char* kAssetKnomi2 = "knomi2";
constexpr const char* kChannels[] = {"stable", "beta"};

struct ManifestAsset {
    std::string url;     // https only
    std::string sha256;  // 64 lowercase hex digits
    uint32_t size = 0;   // bytes, > 0
};

struct Manifest {
    std::string version;       // parses as a semantic version
    std::string tag;           // may be empty
    std::string notes;         // may be empty
    std::string published_at;  // may be empty
    ManifestAsset asset;       // the entry named by the `asset_key` passed to parse_manifest
};

// Parses `json` and checks the entry assets[asset_key]. On false `*err` names the first
// missing or malformed field and `*out` is untouched. version, url, sha256 and size are
// required; tag, notes and published_at are optional strings.
bool parse_manifest(const char* json, const char* asset_key, Manifest* out, std::string* err);

// The manifest URL for a channel under `base` (no trailing slash needed).
std::string manifest_url(const std::string& base, const std::string& channel);

}  // namespace knomi
