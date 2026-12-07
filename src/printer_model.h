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
    bool busy = false;               // idle_timeout reports "Printing": a command or macro is running

    // HelixScreen's own view, from its plugin's companion status. While it is live, progress,
    // layer and layer_total hold HelixScreen's figures instead of Moonraker's.
    bool from_helixscreen = false;
    std::string phase;          // PRINT_START phase name ("BED_MESH"), empty outside one
    int phase_progress = -1;    // 0..100, negative when unknown
    std::string phase_message;
    float phase_left_s = -1.0f;  // seconds until the print itself starts, negative when unknown
    float eta_s = -1.0f;         // HelixScreen's time left in the job, negative when unknown
};

// Seconds left in the job, or a negative value when there is nothing to show.
// HelixScreen's estimate wins when it sent one. Otherwise, early in a print the progress-based figure swings wildly, so the slicer's estimate
// carries the first 5% (and the first minute) when the file has one.
float time_left_s(const PrinterSnapshot& s);

}  // namespace knomi
