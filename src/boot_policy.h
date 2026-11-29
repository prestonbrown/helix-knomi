// SPDX-License-Identifier: GPL-3.0-or-later
//
// The A/B boot guard's decisions, with no flash or NVS access so the desktop tests cover
// them. The firmware's boot_guard stores GuardState in NVS and acts on the result.
//
// A freshly installed image is pending. Every boot of a pending image that our own restart
// did not cause counts against it (a crash, a watchdog, or a power cycle of a hung unit);
// at kMaxPendingBoots it goes back to the previous slot. Restarts the firmware makes by
// itself (rejoining WiFi, applying a boot-time setting) count too, against a looser limit,
// so an image stuck restarting itself also goes back. A confirmed image counts crash boots
// in a row instead: at kSafeModeCrashes it boots with the network and update page only,
// and at kRollBackCrashes, when safe mode crashes as well, it goes back to the previous slot.
#pragma once

#include <cstdint>

namespace knomi {

enum class ResetKind {
    Planned,    // an install, a rollback, or a restart the user asked for from the web page
    Automatic,  // a restart the firmware made by itself: rejoining WiFi, applying a setting
    Crash,      // panic, watchdog, brownout
    Other,      // power on, reset pin, or a software reset we did not mark
};

struct GuardState {
    bool pending = false;     // the running image was installed and has not confirmed itself
    uint8_t fails = 0;        // unplanned boots of the pending image
    uint8_t auto_boots = 0;   // boots of the pending image after an automatic restart
    uint8_t streak = 0;       // crash boots in a row of a confirmed image
};

struct BootDecision {
    GuardState next;
    bool roll_back = false;      // select the previous slot and restart
    bool safe_mode = false;      // run the network and update page only
    bool prev_is_other = false;  // store the other OTA slot as the previous slot
};

// What the guard knows at boot.
struct BootInputs {
    GuardState state;
    bool have_state = false;       // NVS held the guard's state
    bool prev_is_running = false;  // no previous slot is stored, or it names the running one
    bool can_roll_back = false;    // the stored previous slot is another slot the guard could select
    bool other_valid = false;      // the other OTA slot holds an app image
    ResetKind kind = ResetKind::Other;
};

constexpr uint8_t kMaxPendingBoots = 3;
constexpr uint8_t kMaxPendingAutoBoots = 8;
constexpr uint8_t kSafeModeCrashes = 3;
constexpr uint8_t kRollBackCrashes = 2 * kSafeModeCrashes;
constexpr float kConfirmAfterS = 90.0f;
// A unit nobody talks to (no browser) still confirms after this long on WiFi.
constexpr float kConfirmQuietAfterS = 600.0f;
constexpr float kCleanRunS = 300.0f;      // a confirmed image's crash streak clears after this
constexpr float kStoreRetryS = 60.0f;     // a tick whose state did not store tries again after this

// The decision for one boot of an image this guard installed.
BootDecision decide_boot(const GuardState& s, ResetKind kind, bool can_roll_back);

// The decision for one boot, including an image another installer put in place: BTT's stock
// firmware writes none of the guard's state, and an image installed from stock over one of
// ours finds a pending state whose previous slot is the one now running. Such an image is
// armed as a fresh install with the other slot as its way back, when that slot holds an
// image; the installer's restart does not count against it.
BootDecision decide_boot(const BootInputs& in);

// `d` could not be stored. A pending image's count would then never reach its limit, so it
// stops being pending now: back to the previous slot when there is one, else safe mode. An
// adoption that did not store is dropped: the image runs unguarded, keeping the stored
// previous slot. `can_roll_back` describes that stored slot.
BootDecision decide_unstored(const BootDecision& d, bool can_roll_back);

// A pending image is healthy once it has served a web page and run kConfirmAfterS, which
// proves the update page answers whether the unit is on WiFi or on its setup access point,
// or has run kConfirmQuietAfterS with a station address alone.
bool should_confirm(float uptime_s, bool has_station_ip, bool served_page);

// The main loop's step: confirms a pending image once healthy and clears a confirmed image's
// crash streak after a clean run. Returns true when *s changed and needs storing.
bool advance_on_tick(GuardState* s, float uptime_s, bool has_station_ip, bool served_page);

}  // namespace knomi
