// SPDX-License-Identifier: GPL-3.0-or-later
//
// A/B rollback in the app, because BTT's bootloader has none. Installing an update records
// the slot it replaces and marks the new image pending. While pending, every crash reset
// (panic, watchdog, brownout) counts; at kMaxCrashBoots the guard selects the previous slot
// and restarts. The new image confirms itself after running healthy for a while.
#pragma once

namespace knomi::hw {

// Call first thing in app_main, after NVS is up and before anything that could crash.
void boot_guard_early();

// Call from the update handler right before selecting the new image.
void boot_guard_arm();

// Call once the image has run healthy (network and display up for a while).
void boot_guard_confirm();

// "confirmed", or "pending (N crash boots)" for /status.
const char* boot_guard_state();

}  // namespace knomi::hw
