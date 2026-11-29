// SPDX-License-Identifier: GPL-3.0-or-later
//
// Orbits: three faint concentric rings, each carrying small glowing bodies that circle at
// their own pace (the middle ring runs backward) and drag a short fading trail.
#include <algorithm>
#include <cmath>

#include "../effects.h"
#include "../screensaver.h"

namespace knomi {

namespace {

constexpr int kCenter = 120;
constexpr int kRings = 3;
constexpr int kTrail = 5;  // trail dots behind each body

struct RingSpec {
    float radius;
    float speed;  // radians per second, signed
    int bodies;
    int size;
};
constexpr RingSpec kSpecs[kRings] = {
    {66.0f, 0.55f, 1, 10},
    {88.0f, -0.38f, 2, 8},
    {109.0f, 0.26f, 3, 7},
};
constexpr int kMaxBodies = 3;

class OrbitsSaver final : public Screensaver {
protected:
    void on_build(lv_obj_t* root) override {
        for (int r = 0; r < kRings; r++) {
            lv_obj_t* ring = lv_obj_create(root);
            lv_obj_remove_style_all(ring);
            const int d = static_cast<int>(kSpecs[r].radius) * 2;
            lv_obj_set_size(ring, d, d);
            lv_obj_set_pos(ring, kCenter - d / 2, kCenter - d / 2);
            lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_border_width(ring, 1, 0);
            lv_obj_set_style_border_opa(ring, 60, 0);
            lv_obj_set_clickable(ring, false);
            rings_[r] = ring;
            for (int b = 0; b < kSpecs[r].bodies; b++) {
                for (int k = 0; k <= kTrail; k++) {
                    // k == 0 is the body, 1..kTrail the trail from newest to oldest.
                    const int size = k == 0 ? kSpecs[r].size : std::max(2, kSpecs[r].size - 1 - k);
                    lv_obj_t* dot = fx::make_dot(root, size);
                    lv_obj_set_hidden(dot, false);
                    lv_obj_set_style_bg_opa(dot, k == 0 ? 255 : static_cast<lv_opa_t>(150 - k * 26), 0);
                    dots_[r][b][k] = dot;
                }
            }
        }
    }

    void animate(const FaceModel& m, float) override {
        apply_palette(m.palette);
        for (int r = 0; r < kRings; r++) {
            const RingSpec& s = kSpecs[r];
            for (int b = 0; b < s.bodies; b++) {
                const float base = m.now_s * s.speed + b * 2.0f * fx::kPi / s.bodies + r * 1.1f;
                for (int k = 0; k <= kTrail; k++) {
                    // Each trail dot sits a little further back along the orbit.
                    const float a = base - (s.speed > 0 ? 1.0f : -1.0f) * k * 0.085f;
                    const int size = k == 0 ? s.size : std::max(2, s.size - 1 - k);
                    lv_obj_set_pos(dots_[r][b][k], static_cast<int>(kCenter + std::cos(a) * s.radius) - size / 2,
                                   static_cast<int>(kCenter + std::sin(a) * s.radius) - size / 2);
                }
            }
        }
    }

private:
    void apply_palette(const Palette& p) {
        if (applied_ && p.primary == palette_.primary && p.secondary == palette_.secondary &&
            p.info == palette_.info && p.warning == palette_.warning) return;
        palette_ = p;
        applied_ = true;
        const uint32_t colors[kRings] = {p.warning, p.primary, p.info};
        for (int r = 0; r < kRings; r++) {
            lv_obj_set_style_border_color(rings_[r], lv_color_hex(mix_rgb(colors[r], p.screen_bg, 0.3f)), 0);
            for (int b = 0; b < kSpecs[r].bodies; b++) {
                for (int k = 0; k <= kTrail; k++) {
                    lv_obj_set_style_bg_color(dots_[r][b][k], lv_color_hex(colors[r]), 0);
                }
            }
        }
    }

    lv_obj_t* rings_[kRings] = {};
    lv_obj_t* dots_[kRings][kMaxBodies][kTrail + 1] = {};
    Palette palette_;
    bool applied_ = false;
};

}  // namespace

std::unique_ptr<Screensaver> make_orbits_saver() { return std::make_unique<OrbitsSaver>(); }

}  // namespace knomi
