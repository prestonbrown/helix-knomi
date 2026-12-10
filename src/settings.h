// SPDX-License-Identifier: GPL-3.0-or-later
//
// User settings: what the web pages edit and the device stores in NVS. Portable; the
// firmware's settings_store reads and writes it, the web handlers speak its JSON.
#pragma once

#include <cstdint>
#include <string>

namespace knomi {

struct Settings {
    std::string mr_host;           // Moonraker host or IP; empty until configured
    uint16_t mr_port = 7125;
    std::string face = "comet";    // one of kFaces
    std::string colors = "helixscreen";  // palette name; an identifier, resolved by the theme code
    uint8_t brightness = 100;      // percent, kMinBrightness..100
    std::string saver = "rotate";  // "rotate" or the name of one screensaver
    std::string eyes_look = "nozzle";  // the Eyes screensaver's look, or "any" (eyes.h)
    uint16_t done_hold_min = 10;   // minutes the finished-print celebration stays up
    std::string tz = "UTC0";       // POSIX TZ string for the clock, e.g. "EST5EDT,M3.2.0,M11.1.0"
    std::string channel = "stable";  // firmware update channel: "stable" or "beta"

    bool operator==(const Settings& o) const;
    bool operator!=(const Settings& o) const { return !(*this == o); }
};

constexpr uint8_t kMinBrightness = 5;
constexpr uint16_t kMinDoneHoldMin = 1;
constexpr uint16_t kMaxDoneHoldMin = 720;
constexpr size_t kMaxHostLen = 253;
constexpr size_t kMaxNameLen = 24;
constexpr size_t kMaxTzLen = 63;

// The faces the build ships; the web page offers exactly these.
extern const char* const kFaces[];
extern const size_t kFaceCount;

// Normalizes in place: trims the host and clamps brightness and the done hold into range.
// Returns "" when the result is usable, else a message naming the first bad field (the
// struct is then partly normalized and must not be stored).
std::string validate(Settings& s);

// {"mr_host":...,"mr_port":...,"face":...,"colors":...,"brightness":...,"saver":...,
//  "eyes_look":...,"done_hold_min":...,"tz":...,"channel":...}
std::string to_json(const Settings& s);

// Applies a JSON object over `s`: keys that are absent keep their value, unknown keys are
// ignored, a key of the wrong type is an error. `s` changes only when this returns true;
// on false `*err` holds the reason.
bool apply_json(Settings& s, const char* json, std::string* err);

}  // namespace knomi
