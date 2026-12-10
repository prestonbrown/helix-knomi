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
    // NameOnly when the saver draws its own clock and the readout's digits would be a
    // duplicate; Nothing when the saver needs the whole screen for a moment.
    virtual IdleReadout idle_readout() const { return IdleReadout::ClockAndName; }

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
    // The Eyes saver's look, live (the eyes_look setting); other savers ignore it.
    virtual void set_eyes_look(const std::string& /*setting*/) {}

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

constexpr float kCrossfadeS = 1.2f;

// The single savers, in rotation order.
constexpr const char* kSaverNames[] = {"fireflies", "starfield", "analog", "orbits", "eyes"};
constexpr int kSaverCount = sizeof kSaverNames / sizeof kSaverNames[0];

// cfg.name is "rotate" or one of kSaverNames; anything else falls back to "rotate". Either
// way the result owns every saver, so step() can move between them: a single name starts
// there with auto-rotate off.
std::unique_ptr<Screensaver> make_screensaver(const SaverConfig& cfg);
bool is_screensaver_name(const std::string& name);  // "rotate" or a single saver
// The saver's name for people: "Analog clock" for "analog", "Rotating all" for "rotate".
const char* saver_title(const std::string& name);

std::unique_ptr<Screensaver> make_fireflies_saver();
std::unique_ptr<Screensaver> make_starfield_saver();
std::unique_ptr<Screensaver> make_analog_saver();
std::unique_ptr<Screensaver> make_orbits_saver();
std::unique_ptr<Screensaver> make_eyes_saver(const SaverConfig& cfg);

}  // namespace knomi
