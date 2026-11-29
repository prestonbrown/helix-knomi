// SPDX-License-Identifier: GPL-3.0-or-later
//
// Idle screensavers for the round face. A screensaver draws behind the Idle readout and
// shows itself only while the face state is Idle. Faces own one, chosen by name; "rotate"
// owns all of them and cross-fades to the next every few minutes.
#pragma once

#include <memory>
#include <string>

#include "face.h"

namespace knomi {

class Screensaver {
public:
    virtual ~Screensaver() = default;

    // Creates the saver's widgets under `parent`, above anything already there.
    virtual void build(lv_obj_t* parent);
    // Hides the saver outside Idle, animates it inside.
    virtual void tick(const FaceModel& m, float dt);
    // False when the saver draws its own clock and the readout's digits would be a duplicate.
    virtual bool shows_clock() const { return true; }

    // Crossfades to the next (dir > 0) or previous saver in kSaverNames order. False for a
    // saver that has no others to move to.
    virtual bool step(int /*dir*/) { return false; }
    // Shows the named saver ("rotate" turns auto-rotate on and keeps the current one).
    // False for an unknown name or a saver that has no others.
    virtual bool select(const std::string& /*name*/) { return false; }
    // Whether the saver moves on by itself every interval.
    virtual void set_auto_rotate(bool /*on*/) {}
    // The kSaverNames entry being shown (or faded to), or null for a single saver.
    virtual const char* current_name() const { return nullptr; }

    // A saver that is not active stays hidden and is not ticked (used by "rotate").
    void set_active(bool on) { active_ = on; }
    void set_opacity(lv_opa_t opa);

protected:
    virtual void on_build(lv_obj_t* root) = 0;
    virtual void animate(const FaceModel& m, float dt) = 0;

private:
    lv_obj_t* root_ = nullptr;
    bool active_ = true;
};

constexpr float kRotateIntervalS = 600.0f;  // ten minutes
constexpr float kCrossfadeS = 1.2f;

// The single savers, in rotation order.
constexpr const char* kSaverNames[] = {"fireflies", "starfield", "analog", "orbits"};
constexpr int kSaverCount = sizeof kSaverNames / sizeof kSaverNames[0];

// "rotate" or one of kSaverNames. Anything else falls back to "rotate". Either way the
// result owns every saver, so step() can move between them: a single name starts there with
// auto-rotate off. `rotate_interval_s` only matters while auto-rotate is on.
std::unique_ptr<Screensaver> make_screensaver(const std::string& name,
                                              float rotate_interval_s = kRotateIntervalS);
bool is_screensaver_name(const std::string& name);  // "rotate" or a single saver

std::unique_ptr<Screensaver> make_fireflies_saver();
std::unique_ptr<Screensaver> make_starfield_saver();
std::unique_ptr<Screensaver> make_analog_saver();
std::unique_ptr<Screensaver> make_orbits_saver();

}  // namespace knomi
