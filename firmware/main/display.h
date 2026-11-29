// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#include "lvgl.h"

namespace knomi::hw {

// Brings up the GC9A01 and the backlight, shows color bars, and registers an LVGL display.
// Returns nullptr (and logs why) when any step fails.
lv_display_t* display_init();

// Backlight level in percent (0..100).
void display_set_brightness(int percent);

// Completed full-frame flushes per second over the last second.
float display_fps();

}  // namespace knomi::hw
