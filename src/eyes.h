// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Eyes screensaver's character, without LVGL: which mood it is in (Director), how its
// eyes move from moment to moment (Animator), and the geometry of one frame (Frame). The
// saver in savers/eyes.cpp draws a Frame with eyes_draw.h.
//
// A mood is a pose: how far the lids close, where the brows sit, what the pupils are and
// where they look. Every look (nozzle, layers, classic, pixel) draws every pose.
#pragma once

#include <cstdint>
#include <string>

#include "face_state.h"
#include "printer_model.h"

namespace knomi::eyes {

enum class Look { Nozzle, Layers, Classic, Pixel };
constexpr const char* kLookNames[] = {"nozzle", "layers", "classic", "pixel"};
constexpr int kLookCount = sizeof kLookNames / sizeof kLookNames[0];
// The eyes_look setting: one of kLookNames, or "any" for a different look each time the
// saver starts.
constexpr const char* kAnyLook = "any";
// Inline so the settings code can validate without linking the saver.
inline bool is_look_setting(const std::string& name) {
    if (name == kAnyLook) return true;
    for (const char* n : kLookNames)
        if (name == n) return true;
    return false;
}
// The look for a setting. "any" and names this version does not know draw one with `pick`
// (0..1), never `current`.
Look look_for_setting(const std::string& name, float pick, Look current = Look::Nozzle);

enum class Mood { Neutral, SideEye, Pleased, Hearts, Glum, Asleep, Dizzy, Startled, Cooling, Peek };
constexpr int kMoodCount = 10;
const char* to_string(Mood m);
bool parse_mood(const std::string& name, Mood* out);

// How long the moods that follow an event last, in seconds of Idle.
constexpr float kPleasedS = 180.0f;   // after a finished print
constexpr float kHeartsS = 3.0f;      // ...whose first seconds are hearts
constexpr float kGlumS = 300.0f;      // after a cancel or an error
constexpr float kStartledS = 1.6f;
constexpr float kDizzyS = 3.0f;
constexpr float kSideEyeS = 3.5f;
constexpr float kPeekS = 8.0f;
// Idle beats (side-eye, peek) come this often while nothing else is going on.
constexpr float kBeatMinS = 20.0f, kBeatMaxS = 40.0f;
// A bed this warm in Idle (heaters off) is still cooling from a print. Done hands over to
// Idle once the bed is under 40 °C, so this sits below that; cooling ends a little lower
// than it starts, so a bed hovering at the line does not flicker.
constexpr float kWarmBedC = 32.0f;
constexpr float kWarmBedHysteresisC = 2.0f;
// Offline this long (the printer switched off) forgets a cancel or error seen before; a
// firmware restart is much quicker.
constexpr float kForgetOfflineS = 60.0f;
// Night, by the local clock: asleep from 23:00 until 06:00.
constexpr float kNightFromS = 23.0f * 3600.0f, kNightToS = 6.0f * 3600.0f;
// Toolhead acceleration (baseline-free, in g) that startles it, and how many seconds of
// it within a short stretch make it dizzy.
constexpr float kJoltG = 0.2f;
constexpr float kDizzyAfterS = 1.2f;

struct DirectorInput {
    FaceState state = FaceState::Offline;
    JobState job = JobState::Standby;
    float bed_c = 0.0f;  // Idle means no heater has a target
    float clock_s = -1.0f;  // local seconds since midnight, negative when unknown
    float accel_x = 0.0f, accel_y = 0.0f;  // toolhead acceleration in g; 0 without a sensor
};

// Picks the mood from what the printer did. Event moods (pleased, glum) outrank the
// background ones (cooling, asleep); a jolt interrupts anything; idle beats come only on
// the neutral or cooling background.
class Director {
public:
    explicit Director(uint32_t seed = 1);
    // Call every frame, in every state: it watches the state change into Idle.
    void update(const DirectorInput& in, float dt);
    Mood mood() const { return mood_; }
    float mood_age_s() const { return mood_age_; }
    // Holds one mood whatever happens (the simulator's stills).
    void force(Mood m);

private:
    Mood background(const DirectorInput& in) const;
    float rand01();

    uint32_t rng_;
    Mood mood_ = Mood::Neutral;
    float mood_age_ = 0.0f;
    bool forced_ = false;
    FaceState last_state_ = FaceState::Offline;
    JobState last_job_ = JobState::Standby;
    bool job_known_ = false;
    bool failed_ = false;  // a cancel or error seen since the last print started
    enum class After { Nothing, Finished, Failed } after_ = After::Nothing;
    float idle_s_ = 0.0f;       // seconds of Idle since the event in after_
    Mood beat_ = Mood::Neutral;  // a beat or jolt in progress, Neutral for none
    float beat_left_s_ = 0.0f;
    float next_beat_s_ = 0.0f;
    float shake_s_ = 0.0f;
    bool cooling_ = false;
    float offline_s_ = 0.0f;
};

enum class Pupil { Normal, Heart, Spiral };
enum class Closed { No, Sleep, Happy };

// One eye of one frame, in screen pixels. The visible eye is the rounded box, below the
// upper lid's edge and above the lower lid's.
struct Eye {
    float cx = 0, cy = 0, w = 0, h = 0, r = 0;
    float lid_in = 0, lid_out = 0;  // upper lid edge y at the inner and outer side of the box
    float low = 0;                  // lower lid edge y
    float px = 0, py = 0, pr = 0;   // pupil center and radius
    float spin = 0;                 // spiral pupil turn, radians
    float heart = 1;                // heart pupil scale (the beat)
    Closed closed = Closed::No;
    float line_y0 = 0, line_yc = 0;  // a closed eye's curve: ends at y0, control point at yc
    bool brow = false;
    float bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;  // brow, inner end first
};

struct Drop {
    float x = 0, y = 0, r = 0;  // r 0: none
};

struct Zed {
    float x = 0, y = 0, size = 0;
    int opa = 0;
};

struct Frame {
    Look look = Look::Nozzle;
    Pupil pupil = Pupil::Normal;
    Eye eye[2];  // left, right
    bool blush = false;
    float blush_y = 0;
    Drop tear, sweat;
    Zed z[3];
    bool big_clock = false;  // peek: a large clock above the eyes
};

constexpr float kCenter = 120.0f;

// Moves the eyes: blinks at random intervals, darts the pupils between held positions,
// and eases from one mood's pose to the next.
class Animator {
public:
    explicit Animator(uint32_t seed = 7);
    // `mood_age_s` restarts the mood's own motion (the peek's rise, the tear) on a change.
    Frame step(Mood mood, float mood_age_s, float dt, Look look, bool brows);

private:
    float rand01();

    uint32_t rng_;
    double t_ = 0.0;  // a float stops advancing by a frame after about six days
    float next_blink_s_ = 2.0f, blink_t_ = -1.0f;
    float gx_ = 0, gy_ = 0, gx_from_ = 0, gy_from_ = 0, gx_to_ = 0, gy_to_ = 0;
    float dart_t_ = 1.0f, next_dart_s_ = 1.0f;
    bool eased_ = false;
    float ey_ = 0;
    float drop_ = 0, tilt_ = 0, rise_ = 0, brow_y_ = 0, brow_asym_ = 0, brow_tilt_ = 0, eye_scale_ = 1, pupil_scale_ = 1;
};

}  // namespace knomi::eyes
