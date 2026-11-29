// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#include "lvgl.h"

namespace knomi::hw {

// Brings up the GC9A01 and the backlight, fades the boot logo in and out, and registers an
// LVGL display. The backlight is left off: the caller fades it in once a frame is drawn.
// Returns nullptr (and logs why) when any step fails.
lv_display_t* display_init();

// Backlight level in percent (0..100).
void display_set_brightness(int percent);

// Ramps the backlight between two levels over `ms`, blocking the caller meanwhile. The
// boot logo fades in and out this way, and the first frame of the face fades in.
void display_fade(int from_percent, int to_percent, int ms);

// Copies the last whole frame sent to the panel, waiting at most 250 ms for the current one
// to finish. False when frame copies are unavailable. Not reentrant: one caller at a time.
bool display_capture();
// One row of the captured frame as 8-bit R, G, B triples (display_size() of them).
bool display_capture_row(int y, uint8_t* rgb);
int display_size();

// Completed full-frame flushes per second over the last second.
float display_fps();

// Running totals since boot, for profiling. A frame is one LVGL refresh that drew pixels.
struct FrameTotals {
    uint64_t frames = 0;
    uint64_t refr_us = 0;   // whole refresh: layout, render, flush calls and flush waits
    uint64_t wait_us = 0;   // blocked waiting for the previous SPI transfer to finish
    uint64_t flush_us = 0;  // inside the flush callback (queuing the transfer)
    uint64_t px = 0;        // pixels sent to the panel
};
FrameTotals display_totals();

}  // namespace knomi::hw
