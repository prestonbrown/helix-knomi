// SPDX-License-Identifier: GPL-3.0-or-later
//
// Per-widget draw cost: time spent in each child of the screen between its draw-main
// begin and end events, summed per (face, state) bucket. For finding what makes a frame slow.
#pragma once

#include <string>

#include "lvgl.h"

namespace knomi::hw {

// Hooks every direct child of `root` (and `root` itself). Call again after rebuilding.
void draw_profile_attach(lv_obj_t* root);

// Costs from now on are charged to this bucket.
void draw_profile_bucket(int bucket);

// The costliest widgets of a bucket, in ms per frame, given its frame count.
std::string draw_profile_top(int bucket, uint64_t frames, int count);

}  // namespace knomi::hw
