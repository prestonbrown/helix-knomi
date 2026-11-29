// SPDX-License-Identifier: GPL-3.0-or-later
//
// Starfield: stars stream out of the center and streak toward the rim. A star is a depth
// z in (0, 1] and a bearing; its screen radius is kFocal / z, so it accelerates as it nears.
// One object draws every streak straight into the frame, so the cost is one short line
// per star.
#include <cmath>

#include "../effects.h"
#include "../layer_pixels.h"
#include "../screensaver.h"

namespace knomi {

namespace {

constexpr int kCenter = 120;
constexpr int kStars = 80;
constexpr float kFocal = 14.0f;
constexpr float kRimRadius = 138.0f;  // past the 120 px circle, so streaks leave the screen
constexpr float kMinZ = kFocal / kRimRadius;

struct Star {
    float angle = 0, z = 1, speed = 1;
};

class StarfieldSaver final : public Screensaver {
protected:
    void on_build(lv_obj_t* root) override {
        canvas_ = lv_obj_create(root);
        lv_obj_remove_style_all(canvas_);
        lv_obj_set_size(canvas_, 240, 240);
        lv_obj_set_clickable(canvas_, false);
        lv_obj_add_event_cb(canvas_, draw_cb, LV_EVENT_DRAW_MAIN, this);
        for (auto& s : stars_) respawn(s, fx::frand());
    }

    void animate(const FaceModel& m, float dt) override {
        palette_ = m.palette;
        // A slow swell in speed reads as the ship drifting up and down through warp.
        const float cruise = 0.20f + 0.12f * std::sin(m.now_s * 0.35f);
        for (auto& s : stars_) {
            s.z -= cruise * s.speed * dt;
            if (s.z <= kMinZ) respawn(s, 1.0f);
        }
        lv_obj_invalidate(canvas_);
    }

private:
    static void respawn(Star& s, float z_hint) {
        s.angle = fx::frand() * 2.0f * fx::kPi;
        s.z = kMinZ + (1.0f - kMinZ) * z_hint;
        s.speed = 0.6f + fx::frand() * 0.8f;
    }

    static void draw_cb(lv_event_t* e) {
        auto* self = static_cast<StarfieldSaver*>(lv_event_get_user_data(e));
        self->draw(lv_event_get_layer(e));
    }

    void draw(lv_layer_t* layer) {
        px::Target t;
        if (!px::target_for(layer, &t)) return;
        const uint32_t cool = mix_rgb(0xFFFFFF, palette_.secondary, 0.35f);
        for (const Star& s : stars_) {
            const float r = kFocal / s.z;
            if (r < 15.0f) continue;  // hidden behind the readout; not worth a draw
            // The streak is the distance the star travelled over the last ~100 ms.
            const float r0 = kFocal / (s.z + 0.03f * s.speed);
            const float closeness = 1.0f - s.z;
            const float width = r > 90.0f ? 3.0f : (r > 50.0f ? 2.0f : 1.0f);
            const int opa = static_cast<int>(70.0f + 185.0f * std::fmin(1.0f, closeness * 1.6f));
            const uint32_t color = closeness > 0.7f ? 0xFFFFFF : cool;
            const float c = std::cos(s.angle), sn = std::sin(s.angle);
            px::line(t, kCenter + c * r0, kCenter + sn * r0, kCenter + c * r, kCenter + sn * r, width, color, opa);
        }
    }

    lv_obj_t* canvas_ = nullptr;
    Star stars_[kStars];
    Palette palette_;
};

}  // namespace

std::unique_ptr<Screensaver> make_starfield_saver() { return std::make_unique<StarfieldSaver>(); }

}  // namespace knomi
