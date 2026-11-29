// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turns printer snapshots into the one state a face shows. Pure logic: no LVGL, no clock
// of its own (the caller passes the time), so it runs the same in tests, the simulator and
// on the device.
#pragma once

#include <optional>

#include "printer_model.h"

namespace knomi {

enum class FaceState { Offline, Error, Attention, Heating, Printing, Done, Idle };

const char* to_string(FaceState s);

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
};

}  // namespace knomi
