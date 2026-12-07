// SPDX-License-Identifier: GPL-3.0-or-later
#include "face_state.h"

#include <cmath>

namespace knomi {

const char* to_string(FaceState s) {
    switch (s) {
        case FaceState::Offline: return "offline";
        case FaceState::Error: return "error";
        case FaceState::Attention: return "attention";
        case FaceState::Heating: return "heating";
        case FaceState::Printing: return "printing";
        case FaceState::Done: return "done";
        case FaceState::Idle: return "idle";
    }
    return "?";
}

const char* phase_label(const std::string& phase) {
    struct Label {
        const char* phase;
        const char* label;
    };
    static constexpr Label kLabels[] = {
        {"INITIALIZING", "STARTING"},       {"HOMING", "HOMING"},
        {"MOTOR_SYNC", "SYNCING MOTORS"},   {"HEATING_BED", "HEATING BED"},
        {"SOAKING", "SOAKING"},             {"HEATING_CHAMBER", "HEATING CHAMBER"},
        {"HEATING_NOZZLE", "HEATING NOZZLE"}, {"QGL", "LEVELING"},
        {"Z_TILT", "LEVELING"},             {"BED_MESH", "BED MESH"},
        {"CLEANING", "CLEANING"},           {"PURGING", "PURGING"},
    };
    for (const Label& l : kLabels)
        if (phase == l.phase) return l.label;
    return "PREPARING";
}

bool is_heating_phase(const std::string& phase) {
    return phase == "HEATING_BED" || phase == "HEATING_NOZZLE" || phase == "HEATING_CHAMBER" || phase == "SOAKING";
}

bool busy_outside_print(const PrinterSnapshot& s) {
    return s.busy && s.job != JobState::Printing && s.job != JobState::Paused;
}

bool in_start_phase(const PrinterSnapshot& s) {
    return s.job == JobState::Printing && !s.phase.empty() && s.phase != "COMPLETE" && s.phase != "IDLE";
}

bool shows_work(const PrinterSnapshot& s) {
    return !is_heating_phase(s.phase) && (in_start_phase(s) || busy_outside_print(s));
}

float work_fraction(const PrinterSnapshot& s) {
    if (!shows_work(s) || s.phase_progress < 0) return -1.0f;
    return std::fmin(1.0f, static_cast<float>(s.phase_progress) / 100.0f);
}

float time_left_s(const PrinterSnapshot& s) {
    if (s.eta_s >= 0.0f) return s.eta_s;
    const bool early = s.progress < 0.05f || s.print_duration_s < 60.0f;
    if (early) {
        if (s.slicer_estimate_s > 0.0f) {
            const float left = s.slicer_estimate_s - s.print_duration_s;
            return left > 0.0f ? left : 0.0f;
        }
        if (s.progress <= 0.0f) return -1.0f;
    }
    if (s.progress <= 0.0f) return -1.0f;
    const float left = s.print_duration_s / s.progress - s.print_duration_s;
    return left > 0.0f ? left : 0.0f;
}

bool FaceStateMachine::heating(const PrinterSnapshot& s) const {
    const bool nozzle = s.nozzle_target > 0.0f && s.nozzle < s.nozzle_target - cfg_.heating_margin_c;
    const bool bed = s.bed_target > 0.0f && s.bed < s.bed_target - cfg_.heating_margin_c;
    return nozzle || bed;
}

bool at_temperature(const PrinterSnapshot& s) {
    const bool any = s.nozzle_target > 0.0f || s.bed_target > 0.0f;
    const bool nozzle_ok = s.nozzle_target <= 0.0f || s.nozzle >= s.nozzle_target - kAtTempMarginC;
    const bool bed_ok = s.bed_target <= 0.0f || s.bed >= s.bed_target - kAtTempMarginC;
    return any && nozzle_ok && bed_ok;
}

FaceState FaceStateMachine::classify(const PrinterSnapshot& s, float now_s) {
    if (s.klippy == KlippyState::Disconnected || s.klippy == KlippyState::Startup) return FaceState::Offline;
    if (s.klippy == KlippyState::Shutdown || s.klippy == KlippyState::Error || s.job == JobState::Error) {
        done_hold_ = false;
        return FaceState::Error;
    }

    switch (s.job) {
        case JobState::Paused:
            done_hold_ = false;
            return FaceState::Attention;
        case JobState::Printing:
            done_hold_ = false;
            busy_since_ = -1.0f;
            // Klipper reports "printing" while the start macro heats, homes and levels; the
            // print has not moved yet, so that stretch is Heating. HelixScreen names the
            // phase; without it only a heater still climbing shows it.
            return (s.progress < 0.01f && (heating(s) || in_start_phase(s))) ? FaceState::Heating
                                                                              : FaceState::Printing;
        case JobState::Complete:
            if (last_job_ && *last_job_ != JobState::Complete && !done_hold_) {
                done_hold_ = true;
                done_since_ = now_s;
            }
            break;
        case JobState::Standby:
        case JobState::Cancelled:
        case JobState::Error:
            break;
    }

    if (done_hold_) {
        const bool expired = now_s - done_since_ >= cfg_.done_hold_s && s.bed < cfg_.done_bed_cool_c;
        if (!expired) return FaceState::Done;
        done_hold_ = false;
    }
    // A printer working outside a print (homing, leveling, a long macro) may be moving, so
    // it leaves Idle, where touch works.
    if (!busy_outside_print(s)) {
        busy_since_ = -1.0f;
    } else {
        if (busy_since_ < 0.0f) busy_since_ = now_s;
        if (now_s - busy_since_ >= kBusyAfterS) return FaceState::Heating;
    }
    // An idle printer with a heater on shows its temperatures, at target or not: a hot
    // nozzle is worth seeing from across the room. Turning the heaters off brings the clock.
    return s.nozzle_target > 0.0f || s.bed_target > 0.0f ? FaceState::Heating : FaceState::Idle;
}

FaceState FaceStateMachine::update(const PrinterSnapshot& s, float now_s) {
    const FaceState next = classify(s, now_s);
    // A disconnect reports the job as Standby; recording it would make the still-Complete
    // job look new on reconnect and replay Done.
    if (next != FaceState::Offline) last_job_ = s.job;
    if (next != state_) {
        state_ = next;
        state_since_ = now_s;
    }
    return state_;
}

}  // namespace knomi
