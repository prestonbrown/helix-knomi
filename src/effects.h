// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Done celebration that every face shares, and the dot drawing it and the faces use.
// A face builds it in the layer order it wants and ticks it each frame; it shows itself
// only in Done.
#pragma once

#include <vector>

#include "face.h"
#include "pixel_draw.h"

namespace knomi::fx {

constexpr float kPi = 3.14159265f;

float frand();  // 0..1

struct Particle {
    lv_obj_t* obj = nullptr;  // for particles drawn as widgets
    float x = 0, y = 0, vx = 0, vy = 0, life = 0, phase = 0, speed = 0, r = 0, a = 0;
    uint32_t rgb = 0xFFFFFF;
};

// A hidden, unclickable filled circle of the given diameter.
lv_obj_t* make_dot(lv_obj_t* parent, int size);

// One full-screen widget that draws a set of dots, each with an optional glow under it,
// straight into the frame. A face fills it each tick; only the area the dots covered
// last frame and cover now is redrawn.
class DotLayer {
public:
    struct Dot {
        float x, y, r;
        uint32_t rgb;
        int opa;
        int glow_opa = 0;  // 0: no glow; else px::glow() from glow_full to glow_none
        uint32_t glow_rgb = 0;
        float glow_full = 0.0f, glow_none = 0.0f;
    };

    void build(lv_obj_t* parent);
    void clear() { dots_.clear(); }
    void add(const Dot& d) { dots_.push_back(d); }
    // Call after the tick's add()s: invalidates what changed.
    void commit();
    lv_obj_t* obj() const { return obj_; }

private:
    static void draw_cb(lv_event_t* e);
    px::Rect bounds() const;

    lv_obj_t* obj_ = nullptr;
    std::vector<Dot> dots_;
    px::Rect last_{0, 0, -1, -1};
};

// Bursts of colored particles for the first 20 seconds of Done.
class Fireworks {
public:
    void build(lv_obj_t* parent);
    void tick(const FaceModel& m, float dt);

private:
    static constexpr int kCount = 72;
    Particle p_[kCount];
    DotLayer layer_;
    int next_ = 0;
    float timer_ = 0.0f;
};

}  // namespace knomi::fx
