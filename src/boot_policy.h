// SPDX-License-Identifier: GPL-3.0-or-later
//
// The A/B boot guard's decisions, with no flash or NVS access so the desktop tests cover
// them. The firmware's boot_guard stores GuardState in NVS and acts on the result.
//
// A freshly installed image is pending. Every boot of a pending image that our own restart
// did not cause counts against it (a crash, a watchdog, or a power cycle of a hung unit);
// at kMaxPendingBoots it goes back to the previous slot. A confirmed image counts crash
// boots in a row instead, and at kSafeModeCrashes it boots with the network and update
// page only.
#pragma once

#include <cstdint>

namespace knomi {

enum class ResetKind {
    Planned,  // our restart helper marked it: an install, a settings change, a rollback
    Crash,    // panic, watchdog, brownout
    Other,    // power on, reset pin, or a software reset we did not mark
};

struct GuardState {
    bool pending = false;  // the running image was installed and has not confirmed itself
    uint8_t fails = 0;     // unplanned boots of the pending image
    uint8_t streak = 0;    // crash boots in a row of a confirmed image
};

struct BootDecision {
    GuardState next;
    bool roll_back = false;  // select the previous slot and restart
    bool safe_mode = false;  // run the network and update page only
};

constexpr uint8_t kMaxPendingBoots = 3;
constexpr uint8_t kSafeModeCrashes = 3;
constexpr float kConfirmAfterS = 90.0f;
// A unit nobody talks to (no printer set, no browser) still confirms after this long on WiFi.
constexpr float kConfirmQuietAfterS = 600.0f;
constexpr float kCleanRunS = 300.0f;  // a confirmed image's crash streak clears after this

// `can_roll_back`: the previous slot holds an image the guard could select.
BootDecision decide_boot(const GuardState& s, ResetKind kind, bool can_roll_back);

// A pending image is healthy once it has run kConfirmAfterS with a station address and has
// talked to something (an HTTP client or Moonraker), or has run kConfirmQuietAfterS with a
// station address alone.
bool should_confirm(float uptime_s, bool has_station_ip, bool saw_traffic);

}  // namespace knomi
