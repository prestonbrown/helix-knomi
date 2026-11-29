// SPDX-License-Identifier: GPL-3.0-or-later
//
// A face draws the printer state on the round screen. Faces are themes: each one owns its
// widgets under the screen it was built on and redraws itself every tick.
#pragma once

#include <memory>
#include <string>
#include <utility>

#include "face_state.h"
#include "lvgl.h"
#include "palette.h"
#include "printer_model.h"
#include "setup_qr.h"

namespace knomi {

struct FaceModel {
    FaceState state = FaceState::Offline;
    float state_age_s = 0.0f;  // seconds since the state last changed
    float now_s = 0.0f;
    PrinterSnapshot snap;
    Palette palette;
    std::string clock_text;    // "21:47", empty when the time is unknown
    float clock_s = -1.0f;     // local seconds since midnight with a fraction, negative when unknown
    SetupGuide setup;          // shown on the Offline screen when no printer is configured
};

class Screensaver;

class Face {
public:
    virtual ~Face() = default;
    // The Idle screensaver by name ("rotate" or a single one, see screensaver.h). Call
    // before build().
    void set_screensaver(std::string name, float rotate_interval_s = 600.0f) {
        saver_name_ = std::move(name);
        saver_rotate_s_ = rotate_interval_s;
    }
    virtual void build(lv_obj_t* screen) = 0;
    virtual void tick(const FaceModel& m, float dt) = 0;
    // Toolhead acceleration in g, low-pass filtered. Faces that don't move with the
    // toolhead ignore it.
    virtual void accel(float /*ax*/, float /*ay*/) {}
    // The Idle screensaver, after build().
    virtual Screensaver* screensaver() { return nullptr; }

protected:
    std::string saver_name_ = "rotate";
    float saver_rotate_s_ = 600.0f;
};

std::unique_ptr<Face> make_comet_face();
std::unique_ptr<Face> make_slosh_face();

}  // namespace knomi
