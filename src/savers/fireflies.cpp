// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fireflies: glowing dots drifting on loose loops around the face, each pulsing on its own
// phase.
#include <cmath>

#include "../effects.h"
#include "../screensaver.h"

namespace knomi {

namespace {

constexpr int kCenter = 120;
constexpr int kCount = 22;

class FirefliesSaver final : public Screensaver {
protected:
    void on_build(lv_obj_t* root) override {
        for (auto& f : p_) {
            f.obj = fx::make_dot(root, 6);
            lv_obj_set_hidden(f.obj, false);
            lv_obj_set_style_bg_color(f.obj, lv_color_hex(0xDCFF8C), 0);
            lv_obj_set_style_shadow_width(f.obj, 10, 0);
            lv_obj_set_style_shadow_color(f.obj, lv_color_hex(0xB8FF5A), 0);
            f.a = fx::frand() * 2.0f * fx::kPi;
            f.r = 15.0f + fx::frand() * 85.0f;
            f.speed = 0.15f + fx::frand() * 0.35f;
            f.phase = fx::frand() * 2.0f * fx::kPi;
        }
    }

    void animate(const FaceModel& m, float dt) override {
        for (auto& f : p_) {
            f.a += f.speed * dt * 0.5f;
            f.r += std::sin(m.now_s * f.speed + f.phase) * dt * 5.0f;
            f.r = std::fmax(10.0f, std::fmin(100.0f, f.r));
            const float x = kCenter + std::cos(f.a) * f.r;
            const float y = kCenter + std::sin(f.a * 1.3f) * f.r * 0.8f;
            const float glow = 0.35f + 0.65f * std::fmax(0.0f, std::sin(m.now_s * 1.6f + f.phase));
            lv_obj_set_pos(f.obj, static_cast<int>(x) - 3, static_cast<int>(y) - 3);
            lv_obj_set_style_bg_opa(f.obj, static_cast<lv_opa_t>(255.0f * glow), 0);
            lv_obj_set_style_shadow_opa(f.obj, static_cast<lv_opa_t>(160.0f * glow), 0);
        }
    }

private:
    fx::Particle p_[kCount];
};

}  // namespace

std::unique_ptr<Screensaver> make_fireflies_saver() { return std::make_unique<FirefliesSaver>(); }

}  // namespace knomi
