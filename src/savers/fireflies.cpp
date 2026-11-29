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
        layer_.build(root);
        for (auto& f : p_) {
            f.a = fx::frand() * 2.0f * fx::kPi;
            f.r = 15.0f + fx::frand() * 85.0f;
            f.speed = 0.15f + fx::frand() * 0.35f;
            f.phase = fx::frand() * 2.0f * fx::kPi;
        }
    }

    void animate(const FaceModel& m, float dt) override {
        layer_.clear();
        for (auto& f : p_) {
            f.a += f.speed * dt * 0.5f;
            f.r += std::sin(m.now_s * f.speed + f.phase) * dt * 5.0f;
            f.r = std::fmax(10.0f, std::fmin(100.0f, f.r));
            const float x = kCenter + std::cos(f.a) * f.r;
            const float y = kCenter + std::sin(f.a * 1.3f) * f.r * 0.8f;
            const float glow = 0.35f + 0.65f * std::fmax(0.0f, std::sin(m.now_s * 1.6f + f.phase));
            // A 6 px dot on whole pixels in the falloff of LVGL's 10 px box shadow.
            fx::DotLayer::Dot d{std::floor(x), std::floor(y), 3.0f, 0xDCFF8C, static_cast<int>(255.0f * glow)};
            d.glow_opa = static_cast<int>(160.0f * glow);
            d.glow_rgb = 0xB8FF5A;
            d.glow_full = -2.4f;
            d.glow_none = 6.7f;
            layer_.add(d);
        }
        layer_.commit();
    }

private:
    fx::Particle p_[kCount];
    fx::DotLayer layer_;
};

}  // namespace

std::unique_ptr<Screensaver> make_fireflies_saver() { return std::make_unique<FirefliesSaver>(); }

}  // namespace knomi
