// SPDX-License-Identifier: GPL-3.0-or-later
#include "scenario.h"

#include <cmath>
#include <cstring>

namespace knomi::sim {

namespace {

float ramp(float t, float t0, float t1, float a, float b) {
    if (t <= t0) return a;
    if (t >= t1) return b;
    return a + (b - a) * (t - t0) / (t1 - t0);
}

PrinterSnapshot base() {
    PrinterSnapshot s;
    s.klippy = KlippyState::Ready;
    s.printer_name = "Voron 2.4";
    s.host = "192.168.1.112:7125";
    s.nozzle = 215.0f;
    s.nozzle_target = 215.0f;
    s.bed = 60.0f;
    s.bed_target = 60.0f;
    s.layer_total = 340;
    s.slicer_estimate_s = 3.0f * 3600.0f + 41.0f * 60.0f;
    s.filament_rgb = 0xE0463A;
    s.has_filament_color = true;
    return s;
}

void printing_at(PrinterSnapshot& s, float progress) {
    s.job = JobState::Printing;
    s.progress = progress;
    s.layer = static_cast<int>(std::lround(progress * s.layer_total));
    s.print_duration_s = progress * s.slicer_estimate_s * 1.05f;
}

}  // namespace

PrinterSnapshot tour(float t) {
    t = std::fmod(t, kTourLength);
    PrinterSnapshot s = base();
    if (t < 7.0f) {
        s.job = JobState::Printing;
        s.progress = 0.0f;
        s.nozzle = ramp(t, 0.0f, 7.0f, 28.0f, 215.0f);
        return s;
    }
    if (t < 15.0f) { printing_at(s, ramp(t, 7.0f, 15.0f, 0.02f, 0.62f)); return s; }
    if (t < 20.0f) {
        printing_at(s, 0.62f);
        s.job = JobState::Paused;
        s.message = "Filament runout, lane 2";
        return s;
    }
    if (t < 24.0f) { printing_at(s, ramp(t, 20.0f, 24.0f, 0.62f, 1.0f)); return s; }
    if (t < 36.0f) {
        printing_at(s, 1.0f);
        s.job = JobState::Complete;
        s.nozzle_target = 0.0f;
        s.bed_target = 0.0f;
        s.nozzle = ramp(t, 24.0f, 30.0f, 215.0f, 60.0f);
        s.bed = ramp(t, 24.0f, 30.0f, 60.0f, 36.0f);
        return s;
    }
    s.job = JobState::Standby;
    s.klippy = KlippyState::Shutdown;
    s.message = "MCU 'toolhead' lost contact";
    s.nozzle_target = s.bed_target = 0.0f;
    return s;
}

float toolhead_ax(float t) {
    const float cycle = std::fmod(t, 14.0f);
    if (cycle < 8.0f) {
        const float period = 0.55f, ph = std::fmod(t, period) / period;
        auto bump = [](float d) { return std::exp(-(d * 18.0f) * (d * 18.0f)); };
        return bump(ph - 0.5f) - bump(ph) - bump(ph - 1.0f);
    }
    return std::cos(t * 2.2f) * 0.35f;
}

bool still(const char* name, float progress, PrinterSnapshot* out, float* done_age_s) {
    PrinterSnapshot s = base();
    *done_age_s = 2.0f;
    if (!std::strcmp(name, "printing")) printing_at(s, progress);
    else if (!std::strcmp(name, "heating")) { s.job = JobState::Printing; s.nozzle = 25.0f + progress * 190.0f; }
    else if (!std::strcmp(name, "attention")) { printing_at(s, progress); s.job = JobState::Paused; s.message = "Filament runout, lane 2"; }
    else if (!std::strcmp(name, "done")) { printing_at(s, 1.0f); s.job = JobState::Complete; s.bed = 41.0f; s.bed_target = 0.0f; s.nozzle_target = 0.0f; }
    else if (!std::strcmp(name, "error")) { s.klippy = KlippyState::Shutdown; s.message = "MCU 'toolhead' lost contact"; }
    else if (!std::strcmp(name, "idle")) { s.job = JobState::Standby; s.nozzle_target = s.bed_target = 0.0f; s.nozzle = s.bed = 24.0f; }
    else if (!std::strcmp(name, "offline")) { s.klippy = KlippyState::Disconnected; }
    // A preheat from the idle printer: the bed still climbing, then both heaters at target.
    else if (!std::strcmp(name, "preheat")) { s.job = JobState::Standby; s.nozzle = s.nozzle_target = 260.0f; s.bed_target = 100.0f; s.bed = 40.0f + progress * 60.0f; }
    // HelixScreen's PRINT_START phases: a bed mesh partway through, and a heat soak.
    else if (!std::strcmp(name, "meshing")) {
        s.job = JobState::Printing; s.from_helixscreen = true; s.phase = "BED_MESH";
        s.phase_progress = static_cast<int>(progress * 100.0f); s.phase_message = "Probing 12/25"; s.phase_left_s = 95.0f;
    }
    else if (!std::strcmp(name, "soaking")) {
        s.job = JobState::Printing; s.from_helixscreen = true; s.phase = "SOAKING"; s.phase_left_s = 252.0f;
    }
    // Homing or leveling outside a print, with no HelixScreen to name it.
    else if (!std::strcmp(name, "busy")) { s.job = JobState::Standby; s.nozzle_target = s.bed_target = 0.0f; s.nozzle = s.bed = 24.0f; s.busy = true; }
    else if (!std::strcmp(name, "hot")) { s.job = JobState::Standby; s.nozzle = 260.4f; s.nozzle_target = 260.0f; s.bed = 100.2f; s.bed_target = 100.0f; }
    else return false;
    *out = s;
    return true;
}

}  // namespace knomi::sim
