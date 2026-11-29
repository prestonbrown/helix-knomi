// SPDX-License-Identifier: GPL-3.0-or-later
#include "effects.h"

#include <cmath>
#include <cstdlib>

namespace knomi::fx {

namespace {
constexpr int kCenter = 120;
}

float frand() { return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); }

lv_obj_t* make_dot(lv_obj_t* parent, int size) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, size, size);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_clickable(o, false);
    lv_obj_set_hidden(o, true);
    return o;
}

void Fireworks::build(lv_obj_t* parent) {
    for (auto& p : p_) p.obj = make_dot(parent, 4);
}

void Fireworks::tick(const FaceModel& m, float dt) {
    if (m.state == FaceState::Done && m.state_age_s < 20.0f) {
        timer_ -= dt;
        if (timer_ <= 0.0f) {
            timer_ = 0.7f + frand() * 0.8f;
            const float cx = 60.0f + frand() * 120.0f, cy = 50.0f + frand() * 80.0f;
            const lv_color_t c = lv_color_hsv_to_rgb(static_cast<uint16_t>(frand() * 359.0f), 70, 100);
            for (int i = 0; i < 24; i++) {
                Particle& p = p_[next_++ % kCount];
                const float a = i / 24.0f * 2.0f * kPi;
                const float v = 55.0f + frand() * 15.0f;
                p.x = cx;
                p.y = cy;
                p.vx = std::cos(a) * v;
                p.vy = std::sin(a) * v;
                p.life = 1.0f;
                lv_obj_set_style_bg_color(p.obj, c, 0);
                lv_obj_set_hidden(p.obj, false);
            }
        }
    }
    for (auto& p : p_) {
        if (p.life <= 0.0f) continue;
        p.life -= dt * 0.8f;
        p.vy += 45.0f * dt;
        p.vx *= 1.0f - dt * 0.8f;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        if (p.life <= 0.0f || m.state != FaceState::Done) {
            p.life = 0.0f;
            lv_obj_set_hidden(p.obj, true);
            continue;
        }
        lv_obj_set_pos(p.obj, static_cast<int>(p.x) - 2, static_cast<int>(p.y) - 2);
        lv_obj_set_style_bg_opa(p.obj, static_cast<lv_opa_t>(255.0f * p.life), 0);
    }
}

void Fireflies::build(lv_obj_t* parent) {
    for (auto& f : p_) {
        f.obj = make_dot(parent, 6);
        lv_obj_set_style_bg_color(f.obj, lv_color_hex(0xDCFF8C), 0);
        lv_obj_set_style_shadow_width(f.obj, 12, 0);
        lv_obj_set_style_shadow_color(f.obj, lv_color_hex(0xB8FF5A), 0);
    }
}

void Fireflies::tick(const FaceModel& m, float dt) {
    const bool on = m.state == FaceState::Idle;
    if (on && !seeded_) {
        for (auto& f : p_) {
            f.a = frand() * 2.0f * kPi;
            f.r = 15.0f + frand() * 85.0f;
            f.speed = 0.15f + frand() * 0.35f;
            f.phase = frand() * 2.0f * kPi;
        }
        seeded_ = true;
    }
    for (auto& f : p_) {
        if (!on) {
            lv_obj_set_hidden(f.obj, true);
            continue;
        }
        f.a += f.speed * dt * 0.5f;
        f.r += std::sin(m.now_s * f.speed + f.phase) * dt * 5.0f;
        f.r = std::fmax(10.0f, std::fmin(100.0f, f.r));
        const float x = kCenter + std::cos(f.a) * f.r;
        const float y = kCenter + std::sin(f.a * 1.3f) * f.r * 0.8f;
        const float glow = 0.35f + 0.65f * std::fmax(0.0f, std::sin(m.now_s * 1.6f + f.phase));
        lv_obj_set_hidden(f.obj, false);
        lv_obj_set_pos(f.obj, static_cast<int>(x) - 3, static_cast<int>(y) - 3);
        lv_obj_set_style_bg_opa(f.obj, static_cast<lv_opa_t>(255.0f * glow), 0);
        lv_obj_set_style_shadow_opa(f.obj, static_cast<lv_opa_t>(160.0f * glow), 0);
    }
}

}  // namespace knomi::fx
