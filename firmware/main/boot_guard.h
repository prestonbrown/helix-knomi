// SPDX-License-Identifier: GPL-3.0-or-later
//
// A/B rollback and safe mode in the app, because BTT's bootloader has none. The decisions
// live in src/boot_policy.h; this file keeps their state in NVS and acts on them.
//
// Installing an update records the slot it replaces and marks the new image pending; an
// image another installer put in place (BTT's stock firmware) is armed the same way at its
// first boot, with the other slot as its way back. Every restart this firmware means to make
// goes through boot_guard_restart(), which marks it planned or automatic, so any other boot
// of a pending image (crash, watchdog, power cycle) counts against it and enough of them
// select the previous slot. A confirmed image that crashes on several boots in a row starts
// in safe mode (network and update page only), and goes back to the previous slot if safe
// mode crashes too.
#pragma once

#include <cstdint>
#include <string>

#include "esp_partition.h"

namespace knomi::hw {

// Call right after NVS is up, before anything that could crash. May restart into the
// previous slot.
void boot_guard_early();

// NVS would not start even after an erase, so the guard cannot run. Boots the other slot
// when it holds an image; returns when it cannot.
void boot_guard_nvs_failed();

// True when this boot runs the network and update page only.
bool boot_guard_safe_mode();

// Arms the guard for `target` and makes it the boot slot. Returns null on success; on
// failure the guard is left as it was and the reason comes back for the update page. The
// caller then restarts with boot_guard_restart(..., Restart::Planned).
const char* boot_guard_select(const esp_partition_t* target);

enum class Restart {
    Planned,    // an install, or a restart the user asked for from the web page
    Automatic,  // the firmware's own idea: rejoining WiFi, applying a boot-time setting
};

// The one way this firmware restarts on purpose: marks the boot, waits `delay_ms` (so a
// reply can reach the browser) and restarts. Does not return.
[[noreturn]] void boot_guard_restart(uint32_t delay_ms, Restart kind);

// A web page was served in full; evidence the image's update page answers.
void boot_guard_note_page_served();

// Call every main-loop pass, and every second in safe mode. Confirms a pending image once it
// is healthy and clears a confirmed image's crash streak after a clean run. Cheap when there
// is nothing to do.
void boot_guard_tick();

// For /status: "confirmed", "pending (N unplanned boots)", "safe mode (N crash boots)".
std::string boot_guard_state();

}  // namespace knomi::hw
