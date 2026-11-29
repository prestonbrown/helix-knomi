// SPDX-License-Identifier: GPL-3.0-or-later
//
// A/B rollback and safe mode in the app, because BTT's bootloader has none. The decisions
// live in src/boot_policy.h; this file keeps their state in NVS and acts on them.
//
// Installing an update records the slot it replaces and marks the new image pending. Every
// restart this firmware means to make goes through boot_guard_restart(), which marks it
// planned, so any other boot of a pending image (crash, watchdog, power cycle) counts
// against it and enough of them select the previous slot. A confirmed image that crashes
// on several boots in a row starts in safe mode: network and update page only.
#pragma once

#include <cstdint>
#include <string>

#include "esp_partition.h"

namespace knomi::hw {

// Call right after NVS is up, before anything that could crash. May restart into the
// previous slot.
void boot_guard_early();

// True when this boot runs the network and update page only.
bool boot_guard_safe_mode();

// Arms the guard for `target` and makes it the boot slot. On failure the guard is left as
// it was and false is returned. The caller then restarts with boot_guard_restart().
bool boot_guard_select(const esp_partition_t* target);

// The one way this firmware restarts on purpose: marks the boot planned, waits `delay_ms`
// (so a reply can reach the browser) and restarts. Does not return.
[[noreturn]] void boot_guard_restart(uint32_t delay_ms);

// Something talked to the HTTP server; evidence the image's network works.
void boot_guard_note_traffic();

// Call every main-loop pass. Confirms a pending image once it is healthy and clears a
// confirmed image's crash streak after a clean run. Cheap when there is nothing to do.
void boot_guard_tick(bool moonraker_connected);

// For /status: "confirmed", "pending (N unplanned boots)", "safe mode (N crash boots)".
std::string boot_guard_state();

}  // namespace knomi::hw
