// SPDX-License-Identifier: GPL-3.0-or-later
//
// CST816S capacitive touch controller: reset, identify, read one touch point. Absence of
// the chip is not an error for the rest of the firmware.
#pragma once

#include "lvgl.h"
#include "sensor_codec.h"

namespace knomi::hw {

struct TouchConfig {
    // Coordinate transform into the display's frame, applied after the raw read.
    bool swap_xy = false;
    bool invert_x = false;
    bool invert_y = false;
};

// Pulses TP_RST, probes 0x15, reads and logs the chip ID (0xB4 CST816S, 0xB5 CST816T) and
// turns off the controller's auto-sleep. False (after logging) if nothing answers.
bool cst816s_init();

bool cst816s_present();

// Reads the current touch state. False on a bus error or when the chip is absent.
bool cst816s_read(TouchFrame* out);

// Creates an LVGL pointer input device that reports this controller. Not called by default:
// the UI is touch-free during use. Returns null if the chip is absent.
lv_indev_t* cst816s_register_lvgl(const TouchConfig& cfg = {});

// Recovery gesture: initializes the controller if needed, then watches the screen for up to
// window_ms and returns true as soon as a finger has stayed down for hold_ms without a gap.
// Blocks the calling task for at most window_ms; call it before the UI starts.
bool cst816s_long_press_at_boot(uint32_t hold_ms = 1500, uint32_t window_ms = 2500);

}  // namespace knomi::hw
