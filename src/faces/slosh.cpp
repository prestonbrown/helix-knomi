// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slosh: the face is a tank. Fill height is the progress (or the heater's climb while
// heating), and the surface tilts and waves with the toolhead's acceleration from the
// KNOMI 2's LIS2DW12. Paused drains the liquid to the warning color, Done fills it, Error
// empties it behind a red wash, Idle shows the screensaver.
#include <algorithm>
#include <cmath>

#include "../effects.h"
#include "../layer_pixels.h"
#include "../readout.h"
#include "../widget_set.h"
#include "../screensaver.h"

namespace knomi {

namespace {

constexpr int kSize = 240;
constexpr int kCols = 40;          // simulated surface columns
constexpr int kStrip = 3;          // drawn column width in pixels
constexpr int kDrawCols = (kSize + kStrip - 1) / kStrip;
constexpr int kBubbles = 9;

class SloshFace final : public Face {
public:
    void build(lv_obj_t* screen) override {
        screen_ = screen;
        lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

        tank_ = lv_obj_create(screen);
        lv_obj_remove_style_all(tank_);
        lv_obj_set_size(tank_, kSize, kSize);
        lv_obj_set_clickable(tank_, false);
        lv_obj_add_event_cb(tank_, draw_cb, LV_EVENT_DRAW_MAIN, this);

        tint_ = lv_obj_create(screen);
        lv_obj_remove_style_all(tint_);
        lv_obj_set_size(tint_, kSize, kSize);

        saver_ = make_screensaver(saver_name_, saver_rotate_s_);
        saver_->build(screen);
        fireworks_.build(screen);

        rim_ = lv_obj_create(screen);
        lv_obj_remove_style_all(rim_);
        lv_obj_set_size(rim_, kSize, kSize);
        lv_obj_set_clickable(rim_, false);
        lv_obj_add_event_cb(rim_, draw_rim_cb, LV_EVENT_DRAW_MAIN, this);

        readout_.build(screen, true);  // the liquid rises behind the text
    }

    Screensaver* screensaver() override { return saver_.get(); }

    void accel(float ax, float /*ay*/) override { ax_ = ax; }

    void tick(const FaceModel& m, float dt) override {
        model_ = m;
        color_ = state_color(m.state, m.palette);
        ui::set_bg_color(screen_, m.palette.screen_bg);

        step_water(dt);
        level_ += (target_level(m) - level_) * std::fmin(1.0f, dt * 2.0f);
        // The surface once per frame; the draw runs once per band of the screen.
        const float base = kSize - 6 - level_ * (kSize - 12);
        float top = kSize;
        for (int i = 0; i < kDrawCols; i++) {
            surface_y_[i] = base + surface_at(i * kStrip + kStrip * 0.5f);
            top = std::fmin(top, surface_y_[i]);
        }
        // Redraw from the highest surface point (this frame's or last frame's) down, or the
        // whole tank when the state changes (the heating target line sits at the top).
        const int top_row = static_cast<int>(top) - 4;
        lv_area_t dirty = {0, std::max(0, std::min(top_row, last_top_row_)), kSize - 1, kSize - 1};
        if (m.state != last_state_) dirty.y1 = 0;
        lv_obj_invalidate_area(tank_, &dirty);
        last_top_row_ = top_row;
        last_state_ = m.state;

        lv_opa_t tint = LV_OPA_TRANSP;
        if (m.state == FaceState::Error) tint = 110;
        ui::set_bg_color(tint_, color_);
        ui::set_bg_opa(tint_, tint);

        const bool rim = m.snap.has_filament_color && m.state != FaceState::Error &&
                         m.state != FaceState::Idle && m.state != FaceState::Offline;
        lv_obj_set_hidden(rim_, !rim);
        if (rim_rgb_ != m.snap.filament_rgb) {
            rim_rgb_ = m.snap.filament_rgb;
            lv_obj_invalidate(rim_);
        }

        fireworks_.tick(m, dt);
        saver_->tick(m, dt);
        readout_.update(m, saver_->shows_clock(), 114.0f);  // inside the rim
    }

private:
    static float target_level(const FaceModel& m) {
        const PrinterSnapshot& s = m.snap;
        switch (m.state) {
            case FaceState::Printing: return s.progress;
            case FaceState::Attention: return s.progress;
            case FaceState::Heating: {
                const bool nozzle_first = s.nozzle_target > 0.0f &&
                    (s.bed_target <= 0.0f || s.nozzle_target - s.nozzle >= s.bed_target - s.bed);
                const float cur = nozzle_first ? s.nozzle : s.bed;
                const float tgt = nozzle_first ? s.nozzle_target : s.bed_target;
                return tgt > 25.0f ? std::fmax(0.0f, std::fmin(1.0f, (cur - 25.0f) / (tgt - 25.0f))) : 0.0f;
            }
            case FaceState::Done: return 1.0f;
            case FaceState::Error:
            case FaceState::Idle:
            case FaceState::Offline: return 0.0f;
        }
        return 0.0f;
    }

    // A damped wave over kCols columns. The accelerometer sets how far the surface wants
    // to tilt; neighbor coupling turns sudden reversals into traveling waves.
    void step_water(float dt) {
        tilt_ += (-ax_ * 22.0f - tilt_) * std::fmin(1.0f, dt * 6.0f);
        const int substeps = 4;
        const float h = dt / substeps;
        for (int k = 0; k < substeps; k++) {
            for (int i = 0; i < kCols; i++) {
                const float x = i / static_cast<float>(kCols - 1) - 0.5f;
                const float target = tilt_ * x * 2.0f;
                const float left = i > 0 ? hgt_[i - 1] : hgt_[i];
                const float right = i < kCols - 1 ? hgt_[i + 1] : hgt_[i];
                vel_[i] += ((left + right - 2.0f * hgt_[i]) * 90.0f + (target - hgt_[i]) * 14.0f) * h;
                vel_[i] *= std::pow(0.18f, h);
            }
            for (int i = 0; i < kCols; i++) hgt_[i] += vel_[i] * h;
        }
    }

    float surface_at(float x) const {
        const float f = x / (kSize - 1) * (kCols - 1);
        const int i = static_cast<int>(f);
        const float t = f - i;
        const float a = hgt_[i], b = hgt_[i < kCols - 1 ? i + 1 : i];
        const float ripple = std::sin(f * 0.7f + model_.now_s * 2.4f) * 1.2f +
            (model_.state == FaceState::Heating ? std::sin(f * 1.9f - model_.now_s * 7.0f) * 1.5f : 0.0f);
        return a + (b - a) * t + ripple;
    }

    static void draw_cb(lv_event_t* e) {
        auto* self = static_cast<SloshFace*>(lv_event_get_user_data(e));
        self->draw(lv_event_get_layer(e));
    }

    static void draw_rim_cb(lv_event_t* e) {
        auto* self = static_cast<SloshFace*>(lv_event_get_user_data(e));
        px::Target t;
        if (!px::target_for(lv_event_get_layer(e), &t)) return;
        px::Arc a;
        a.cx = a.cy = 119.5f;  // LVGL centered the 239 px rim half a pixel up-left
        a.r = 117.0f;
        a.half_w = 2.5f;
        px::arc(t, a, self->rim_rgb_, LV_OPA_COVER);
    }

    void draw(lv_layer_t* layer) {
        if (level_ < 0.003f && model_.state != FaceState::Heating) return;
        const float base = kSize - 6 - level_ * (kSize - 12);
        const uint32_t deep = mix_rgb(color_, model_.palette.screen_bg, 0.6f);

        px::Target pix;
        if (px::target_for(layer, &pix)) {
            // Flat-topped columns, each shaded from the state color at its top to the deep
            // color at the bottom, under a soft highlight joining the column centers.
            float prev_y = 0.0f;
            for (int x = 0; x < kSize; x += kStrip) {
                const float y = surface_y_[x / kStrip];
                const int top = y < 0.0f ? 0 : static_cast<int>(y);
                if (top <= kSize - 1) px::column(pix, x, x + kStrip - 1, top, kSize - 1, color_, deep);
                if (x > 0) px::line(pix, x - kStrip * 0.5f, prev_y, x + kStrip * 0.5f, y, 2.0f, 0xFFFFFF, 90);
                prev_y = y;
            }
        }

        if (model_.state == FaceState::Heating) {
            lv_draw_rect_dsc_t b;
            lv_draw_rect_dsc_init(&b);
            b.radius = LV_RADIUS_CIRCLE;
            b.bg_color = lv_color_hex(0xFFFFFF);
            b.bg_opa = 90;
            for (int i = 0; i < kBubbles; i++) {
                const float span = kSize - base + 10.0f;
                const float by = kSize - std::fmod(model_.now_s * 40.0f + i * 37.0f, span);
                if (by <= base + 6.0f) continue;
                const float bx = static_cast<float>((i * 53 + 17) % kSize) + std::sin(model_.now_s * 3.0f + i) * 3.0f;
                const int r = 2 + i % 3;
                lv_area_t a = {static_cast<int32_t>(bx) - r, static_cast<int32_t>(by) - r, static_cast<int32_t>(bx) + r, static_cast<int32_t>(by) + r};
                lv_draw_rect(layer, &b, &a);
            }
            // Target line: the tank is full when the heater reaches its target.
            lv_draw_line_dsc_t t;
            lv_draw_line_dsc_init(&t);
            t.color = lv_color_hex(0xFFFFFF);
            t.opa = 120;
            t.width = 1;
            t.dash_width = 5;
            t.dash_gap = 5;
            t.p1 = {40, 7};
            t.p2 = {200, 7};
            lv_draw_line(layer, &t);
        }
    }

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* tank_ = nullptr;
    lv_obj_t* tint_ = nullptr;
    lv_obj_t* rim_ = nullptr;
    uint32_t rim_rgb_ = 0;
    Readout readout_;
    fx::Fireworks fireworks_;
    std::unique_ptr<Screensaver> saver_;
    FaceModel model_;
    uint32_t color_ = 0;
    float hgt_[kCols] = {};
    float surface_y_[kDrawCols] = {};  // screen y of each drawn column's top
    int last_top_row_ = 0;
    FaceState last_state_ = FaceState::Offline;
    float vel_[kCols] = {};
    float tilt_ = 0.0f, ax_ = 0.0f, level_ = 0.0f;
};

}  // namespace

std::unique_ptr<Face> make_slosh_face() { return std::make_unique<SloshFace>(); }

}  // namespace knomi
