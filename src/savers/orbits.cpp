// SPDX-License-Identifier: GPL-3.0-or-later
//
// Orbits: three faint concentric rings, each carrying small glowing bodies that circle at
// their own pace (the middle ring runs backward) and drag a short fading trail.
#include <algorithm>
#include <cmath>

#include "../effects.h"
#include "../layer_pixels.h"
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

class OrbitsSaver final : public Screensaver {
protected:
    void on_build(lv_obj_t* root) override {
        rings_ = lv_obj_create(root);
        lv_obj_remove_style_all(rings_);
        lv_obj_set_size(rings_, 240, 240);
        lv_obj_set_clickable(rings_, false);
        lv_obj_add_event_cb(rings_, draw_rings_cb, LV_EVENT_DRAW_MAIN, this);
        bodies_.build(root);
    }

    void animate(const FaceModel& m, float) override {
        apply_palette(m.palette);
        bodies_.clear();
        for (int r = 0; r < kRings; r++) {
            const RingSpec& s = kSpecs[r];
            for (int b = 0; b < s.bodies; b++) {
                const float base = m.now_s * s.speed + b * 2.0f * fx::kPi / s.bodies + r * 1.1f;
                for (int k = 0; k <= kTrail; k++) {
                    // k == 0 is the body, 1..kTrail the trail from newest to oldest; each trail
                    // dot sits a little further back along the orbit.
                    const float a = base - (s.speed > 0 ? 1.0f : -1.0f) * k * 0.085f;
                    const int size = k == 0 ? s.size : std::max(2, s.size - 1 - k);
                    // A dot of `size` pixels placed on whole pixels, as a widget would be.
                    const float x = static_cast<int>(kCenter + std::cos(a) * s.radius) - size / 2 + size * 0.5f;
                    const float y = static_cast<int>(kCenter + std::sin(a) * s.radius) - size / 2 + size * 0.5f;
                    bodies_.add({x, y, size * 0.5f, colors_[r], k == 0 ? 255 : 150 - k * 26});
                }
            }
        }
        bodies_.commit();
    }

private:
    void apply_palette(const Palette& p) {
        if (applied_ && p.primary == palette_.primary && p.secondary == palette_.secondary &&
            p.info == palette_.info && p.warning == palette_.warning && p.screen_bg == palette_.screen_bg) return;
        palette_ = p;
        applied_ = true;
        const uint32_t colors[kRings] = {p.warning, p.primary, p.info};
        for (int r = 0; r < kRings; r++) colors_[r] = colors[r];
        lv_obj_invalidate(rings_);
    }

    // Faint one-pixel rings, inside circles of the spec radius.
    static void draw_rings_cb(lv_event_t* e) {
        auto* self = static_cast<OrbitsSaver*>(lv_event_get_user_data(e));
        px::Target t;
        if (!px::target_for(lv_event_get_layer(e), &t)) return;
        for (int r = 0; r < kRings; r++) {
            px::Arc a;
            a.cx = a.cy = static_cast<float>(kCenter);
            a.r = kSpecs[r].radius - 0.5f;
            a.half_w = 0.5f;
            px::arc(t, a, mix_rgb(self->colors_[r], self->palette_.screen_bg, 0.3f), 60);
        }
    }

    lv_obj_t* rings_ = nullptr;
    fx::DotLayer bodies_;
    uint32_t colors_[kRings] = {};
    Palette palette_;
    bool applied_ = false;
};

}  // namespace

std::unique_ptr<Screensaver> make_orbits_saver() { return std::make_unique<OrbitsSaver>(); }

}  // namespace knomi
