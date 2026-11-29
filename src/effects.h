// SPDX-License-Identifier: GPL-3.0-or-later
//
// Particle effects that every face shares: the Done celebration and the Idle fireflies.
// A face builds them in the layer order it wants and ticks them each frame; each one
// shows itself only in its own state.
#pragma once

#include "face.h"

namespace knomi::fx {

constexpr float kPi = 3.14159265f;

float frand();  // 0..1

struct Particle {
    lv_obj_t* obj = nullptr;
    float x = 0, y = 0, vx = 0, vy = 0, life = 0, phase = 0, speed = 0, r = 0, a = 0;
};

// A hidden, unclickable filled circle of the given diameter.
lv_obj_t* make_dot(lv_obj_t* parent, int size);

// Bursts of colored particles for the first 20 seconds of Done.
class Fireworks {
public:
    void build(lv_obj_t* parent);
    void tick(const FaceModel& m, float dt);

private:
    static constexpr int kCount = 72;
    Particle p_[kCount];
    int next_ = 0;
    float timer_ = 0.0f;
};

// Glowing dots drifting around the face while Idle.
class Fireflies {
public:
    void build(lv_obj_t* parent);
    void tick(const FaceModel& m, float dt);

private:
    static constexpr int kCount = 22;
    Particle p_[kCount];
    bool seeded_ = false;
};

}  // namespace knomi::fx
