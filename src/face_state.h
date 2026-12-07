// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turns printer snapshots into the one state a face shows. Pure logic: no LVGL, no clock
// of its own (the caller passes the time), so it runs the same in tests, the simulator and
// on the device.
#pragma once

#include <optional>
#include <string>

#include "printer_model.h"

namespace knomi {

enum class FaceState { Offline, Error, Attention, Heating, Printing, Done, Idle };

const char* to_string(FaceState s);

// A command or macro running outside a print (homing, leveling) leaves Idle after this long,
// so a quick command does not flash the face.
constexpr float kBusyAfterS = 2.0f;

// HelixScreen's PRINT_START phase name as a short label for the screen: "BED_MESH" reads
// "BED MESH", "QGL" and "Z_TILT" read "LEVELING". Names it does not know read "PREPARING".
const char* phase_label(const std::string& phase);
// True for the phases that wait on a heater, where the temperature is the reading to show.
bool is_heating_phase(const std::string& phase);
// True when a command or macro runs while no print is printing or paused: homing or
// leveling between prints, whatever print_stats still says about the last one.
bool busy_outside_print(const PrinterSnapshot& s);
// True while HelixScreen reports a PRINT_START phase still to finish in a print.
bool in_start_phase(const PrinterSnapshot& s);
// True when the Heating face shows work that is not heating (a start phase such as a bed
// mesh, or a command outside a print) instead of a heater.
bool shows_work(const PrinterSnapshot& s);
// How far that work is, 0..1, from HelixScreen's phase progress; negative when the face shows
// a heater or the progress is unknown.
float work_fraction(const PrinterSnapshot& s);

// How close to its target a heater counts as there.
constexpr float kAtTempMarginC = 3.0f;

// True when at least one heater has a target and every heater with one is within
// kAtTempMarginC of it.
bool at_temperature(const PrinterSnapshot& s);

struct FaceStateConfig {
    float done_hold_s = 600.0f;       // Done stays at least this long...
    float done_bed_cool_c = 40.0f;    // ...and until the bed is below this
    float heating_margin_c = kAtTempMarginC;  // a heater this far under its target is still heating
};

class FaceStateMachine {
public:
    explicit FaceStateMachine(FaceStateConfig cfg = {}) : cfg_(cfg) {}

    // Feed the latest snapshot; returns the state to show. now_s is any monotonic clock.
    FaceState update(const PrinterSnapshot& s, float now_s);

    FaceState state() const { return state_; }
    float state_since_s() const { return state_since_; }

private:
    FaceState classify(const PrinterSnapshot& s, float now_s);
    bool heating(const PrinterSnapshot& s) const;

    FaceStateConfig cfg_;
    FaceState state_ = FaceState::Offline;
    float state_since_ = 0.0f;
    bool done_hold_ = false;
    float done_since_ = 0.0f;
    // The job state last seen while connected. Empty until the first connection, so a
    // print that finished before boot does not celebrate again.
    std::optional<JobState> last_job_;
    float busy_since_ = -1.0f;  // when the printer last turned busy outside a print, negative when not
};

}  // namespace knomi
