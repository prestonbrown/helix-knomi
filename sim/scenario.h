// SPDX-License-Identifier: GPL-3.0-or-later
//
// A scripted fake printer for the simulator: one snapshot per point in time.
#pragma once

#include "printer_model.h"

namespace knomi::sim {

// The "tour" walks every state in about 40 seconds and then repeats.
constexpr float kTourLength = 40.0f;
PrinterSnapshot tour(float t);

// Simulated toolhead acceleration in g along X: infill zig-zags with sharp reversals for
// eight seconds, then six seconds of smooth perimeter loops.
float toolhead_ax(float t);

// A frozen snapshot for one named state ("heating", "printing", "attention", "done",
// "error", "idle", "offline") at a given progress, for stills.
bool still(const char* name, float progress, PrinterSnapshot* out, float* done_age_s);

}  // namespace knomi::sim
