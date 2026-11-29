// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the faces know about the printer. Filled from Moonraker on the device and from a
// script in the simulator; nothing here depends on LVGL or JSON.
#pragma once

#include <cstdint>
#include <string>

namespace knomi {

// Klipper's print_stats.state.
enum class JobState { Standby, Printing, Paused, Complete, Cancelled, Error };

// Moonraker's view of Klippy (webhooks.state), plus "no Moonraker at all".
enum class KlippyState { Disconnected, Startup, Ready, Shutdown, Error };

struct PrinterSnapshot {
    KlippyState klippy = KlippyState::Disconnected;
    JobState job = JobState::Standby;
    float progress = 0.0f;  // 0..1
    float nozzle = 0.0f, nozzle_target = 0.0f;
    float bed = 0.0f, bed_target = 0.0f;
    int layer = 0, layer_total = 0;
    float print_duration_s = 0.0f;   // print_stats.print_duration
    float slicer_estimate_s = 0.0f;  // file metadata estimated_time, 0 if unknown
    std::string message;             // print_stats.message or webhooks.state_message
    std::string printer_name;
    std::string host;                // what we are connecting to, for the offline face
    uint32_t filament_rgb = 0;       // 0xRRGGBB
    bool has_filament_color = false;
};

// Seconds left in the job, or a negative value when there is nothing to show.
// Early in a print the progress-based figure swings wildly, so the slicer's estimate
// carries the first 5% (and the first minute) when the file has one.
float time_left_s(const PrinterSnapshot& s);

}  // namespace knomi
