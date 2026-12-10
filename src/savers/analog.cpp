// SPDX-License-Identifier: GPL-3.0-or-later
//
// Analog clock: tick marks on the rim, hour and minute hands, and a second hand that sweeps
// continuously. The dial is drawn once; the hands object redraws only the rectangles the
// hands moved through.
#include <algorithm>
#include <cmath>

#include "../effects.h"
#include "../screensaver.h"

namespace knomi {

namespace {

constexpr float kCx = 120.0f, kCy = 120.0f;
constexpr float kPi = fx::kPi;

struct Hand {
    float len, tail, width;
};
constexpr Hand kHour = {58.0f, 8.0f, 7.0f};
constexpr Hand kMinute = {88.0f, 10.0f, 5.0f};
constexpr Hand kSecond = {100.0f, 22.0f, 2.0f};

struct Segment {
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

class AnalogSaver final : public Screensaver {
public:
    IdleReadout idle_readout() const override { return IdleReadout::NameOnly; }

protected:
    void on_build(lv_obj_t* root) override {
        dial_ = full_size_obj(root);
        lv_obj_add_event_cb(dial_, dial_cb, LV_EVENT_DRAW_MAIN, this);
        hands_ = full_size_obj(root);
        lv_obj_add_event_cb(hands_, hands_cb, LV_EVENT_DRAW_MAIN, this);
    }

    void animate(const FaceModel& m, float) override {
        if (!(palette_.primary == m.palette.primary && palette_.text == m.palette.text &&
              palette_.secondary == m.palette.secondary)) {
            palette_ = m.palette;
            lv_obj_invalidate(dial_);
            lv_obj_invalidate(hands_);
        }
        // Without a wall clock the hands show the classic 10:08 and the second hand runs.
        const float t = m.clock_s >= 0.0f ? m.clock_s : 10.0f * 3600.0f + 8.0f * 60.0f + m.now_s;
        const float sec = std::fmod(t, 60.0f);
        const float min = std::fmod(t / 60.0f, 60.0f);
        const float hour = std::fmod(t / 3600.0f, 12.0f);

        Segment next[3];
        next[0] = hand_segment(hour / 12.0f, kHour);
        next[1] = hand_segment(min / 60.0f, kMinute);
        next[2] = hand_segment(sec / 60.0f, kSecond);
        for (int i = 0; i < 3; i++) {
            if (valid_ && same(next[i], seg_[i])) continue;
            invalidate_segment(seg_[i], i);
            invalidate_segment(next[i], i);
            seg_[i] = next[i];
        }
        valid_ = true;
    }

private:
    static lv_obj_t* full_size_obj(lv_obj_t* parent) {
        lv_obj_t* o = lv_obj_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, 240, 240);
        lv_obj_set_clickable(o, false);
        return o;
    }

    static Segment hand_segment(float turns, const Hand& h) {
        const float a = turns * 2.0f * kPi;
        const float sx = std::sin(a), sy = -std::cos(a);
        return {static_cast<int>(std::lround(kCx - sx * h.tail)), static_cast<int>(std::lround(kCy - sy * h.tail)),
                static_cast<int>(std::lround(kCx + sx * h.len)), static_cast<int>(std::lround(kCy + sy * h.len))};
    }

    static bool same(const Segment& a, const Segment& b) {
        return a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
    }

    void invalidate_segment(const Segment& s, int which) {
        const int pad = (which == 0 ? 6 : (which == 1 ? 5 : 4)) + 2;
        lv_area_t a;
        a.x1 = std::min(s.x1, s.x2) - pad;
        a.y1 = std::min(s.y1, s.y2) - pad;
        a.x2 = std::max(s.x1, s.x2) + pad;
        a.y2 = std::max(s.y1, s.y2) + pad;
        lv_obj_invalidate_area(hands_, &a);
    }

    static void dial_cb(lv_event_t* e) {
        auto* self = static_cast<AnalogSaver*>(lv_event_get_user_data(e));
        self->draw_dial(lv_event_get_layer(e));
    }
    static void hands_cb(lv_event_t* e) {
        auto* self = static_cast<AnalogSaver*>(lv_event_get_user_data(e));
        self->draw_hands(lv_event_get_layer(e));
    }

    void draw_dial(lv_layer_t* layer) {
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.round_start = d.round_end = 1;
        for (int i = 0; i < 60; i++) {
            const bool hour = i % 5 == 0;
            const bool quarter = i % 15 == 0;
            const float a = i * 6.0f * kPi / 180.0f;
            const float inner = quarter ? 96.0f : (hour ? 99.0f : 107.0f);
            const float outer = 112.0f;
            d.width = quarter ? 5 : (hour ? 3 : 1);
            d.opa = hour ? LV_OPA_COVER : 110;
            d.color = lv_color_hex(quarter ? palette_.primary : palette_.text);
            d.p1 = {static_cast<lv_value_precise_t>(kCx + std::sin(a) * inner), static_cast<lv_value_precise_t>(kCy - std::cos(a) * inner)};
            d.p2 = {static_cast<lv_value_precise_t>(kCx + std::sin(a) * outer), static_cast<lv_value_precise_t>(kCy - std::cos(a) * outer)};
            lv_draw_line(layer, &d);
        }
    }

    void draw_hands(lv_layer_t* layer) {
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.round_start = d.round_end = 1;
        const Hand* hands[3] = {&kHour, &kMinute, &kSecond};
        const uint32_t colors[3] = {palette_.text, palette_.text, palette_.primary};
        for (int i = 0; i < 3; i++) {
            d.width = static_cast<int32_t>(hands[i]->width);
            d.color = lv_color_hex(colors[i]);
            d.p1 = {static_cast<lv_value_precise_t>(seg_[i].x1), static_cast<lv_value_precise_t>(seg_[i].y1)};
            d.p2 = {static_cast<lv_value_precise_t>(seg_[i].x2), static_cast<lv_value_precise_t>(seg_[i].y2)};
            lv_draw_line(layer, &d);
        }
        lv_draw_rect_dsc_t hub;
        lv_draw_rect_dsc_init(&hub);
        hub.radius = LV_RADIUS_CIRCLE;
        hub.bg_color = lv_color_hex(palette_.primary);
        lv_area_t a = {115, 115, 124, 124};
        lv_draw_rect(layer, &hub, &a);
    }

    lv_obj_t* dial_ = nullptr;
    lv_obj_t* hands_ = nullptr;
    Segment seg_[3];
    bool valid_ = false;
    Palette palette_;
};

}  // namespace

std::unique_ptr<Screensaver> make_analog_saver() { return std::make_unique<AnalogSaver>(); }

}  // namespace knomi
