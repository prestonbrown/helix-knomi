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
    // Toolhead acceleration in g, low-pass filtered with gravity removed; 0 without a sensor.
    float accel_x = 0.0f, accel_y = 0.0f;
    SetupGuide setup;          // shown on the Offline screen when no printer is configured
};

class Screensaver;

// What the readout shows over the Idle screensaver.
enum class IdleReadout { ClockAndName, NameOnly, Nothing };

// How a face's Idle screensaver is set up (screensaver.h).
struct SaverConfig {
    std::string name = "rotate";       // "rotate" or one of kSaverNames
    float rotate_interval_s = 600.0f;  // only while auto-rotate is on
    std::string eyes_look = "nozzle";  // the eyes_look setting (eyes.h)
    std::string eyes_mood;             // empty: the Eyes saver picks its mood; else it holds this one
};

class Face {
public:
    virtual ~Face() = default;
    // The Idle screensaver. Call before build().
    void set_screensaver(SaverConfig cfg) { saver_cfg_ = std::move(cfg); }
    virtual void build(lv_obj_t* screen) = 0;
    virtual void tick(const FaceModel& m, float dt) = 0;
    // The Idle screensaver, after build().
    virtual Screensaver* screensaver() { return nullptr; }

protected:
    SaverConfig saver_cfg_;
};

std::unique_ptr<Face> make_comet_face();
std::unique_ptr<Face> make_slosh_face();

}  // namespace knomi
