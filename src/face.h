// SPDX-License-Identifier: GPL-3.0-or-later
//
// A face draws the printer state on the round screen. Faces are themes: each one owns its
// widgets under the screen it was built on and redraws itself every tick.
#pragma once

#include <memory>
#include <string>

#include "face_state.h"
#include "lvgl.h"
#include "palette.h"
#include "printer_model.h"

namespace knomi {

struct FaceModel {
    FaceState state = FaceState::Offline;
    float state_age_s = 0.0f;  // seconds since the state last changed
    float now_s = 0.0f;
    PrinterSnapshot snap;
    Palette palette;
    std::string clock_text;    // "21:47", empty when the time is unknown
};

class Face {
public:
    virtual ~Face() = default;
    virtual void build(lv_obj_t* screen) = 0;
    virtual void tick(const FaceModel& m, float dt) = 0;
    // Toolhead acceleration in g, low-pass filtered. Faces that don't move with the
    // toolhead ignore it.
    virtual void accel(float /*ax*/, float /*ay*/) {}
};

std::unique_ptr<Face> make_comet_face();
std::unique_ptr<Face> make_slosh_face();

}  // namespace knomi
