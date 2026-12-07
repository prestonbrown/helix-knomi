// SPDX-License-Identifier: GPL-3.0-or-later
//
// Comet ring: a thick progress ring whose bright head sheds sparks. The center stays calm
// for the readout. Heating turns the ring into a flickering ember arc, Needs you pulses
// the whole ring, Done fires bursts of particles, Idle shows the screensaver.
#include <cmath>
#include <cstdlib>

#include "../effects.h"
#include "../face.h"
#include "../layer_pixels.h"
#include "../readout.h"
#include "../screensaver.h"
#include "../widget_set.h"

namespace knomi {

namespace {

constexpr int kSize = 240;
constexpr int kCenter = kSize / 2;
constexpr int kRingWidth = 18;
constexpr int kRingRadius = 102;  // centerline
constexpr int kSparks = 28;
constexpr float kHeadRadius = 7.0f;
using fx::frand;
using fx::kPi;
using fx::Particle;

// One arc of the ring as drawn this frame. opa 0 hides it.
struct ArcLook {
    px::Arc arc;
    uint32_t rgb = 0;
    int opa = 0;
    bool operator==(const ArcLook& o) const {
        return rgb == o.rgb && opa == o.opa && arc.start_deg == o.arc.start_deg && arc.end_deg == o.arc.end_deg &&
               arc.r == o.arc.r && arc.half_w == o.arc.half_w;
    }
};

px::Arc ring_arc(float start_deg, float end_deg) {
    px::Arc a;
    a.cx = a.cy = static_cast<float>(kCenter);
    a.r = kRingRadius;
    a.half_w = kRingWidth / 2.0f;
    a.start_deg = start_deg;
    a.end_deg = end_deg;
    return a;
}

void invalidate(lv_obj_t* obj, const px::Rect& r) {
    if (r.x1 > r.x2) return;
    const lv_area_t a = px::to_lv(r);
    lv_obj_invalidate_area(obj, &a);
}

// Redraws only what changed between two looks of one arc: the moved ends when only the
// span changed, all of both otherwise.
void invalidate_change(lv_obj_t* obj, const ArcLook& was, const ArcLook& now) {
    if (was == now) return;
    if (was.opa == 0 && now.opa == 0) return;
    const bool same_paint = was.rgb == now.rgb && was.opa == now.opa && was.arc.r == now.arc.r &&
                            was.arc.half_w == now.arc.half_w;
    const bool full = was.arc.end_deg - was.arc.start_deg >= 360.0f || now.arc.end_deg - now.arc.start_deg >= 360.0f;
    if (!same_paint || full) {
        if (was.opa) invalidate(obj, px::arc_bounds(was.arc));
        if (now.opa) invalidate(obj, px::arc_bounds(now.arc));
        return;
    }
    px::Arc ends = now.arc;
    if (was.arc.start_deg != now.arc.start_deg) {
        ends.start_deg = std::fmin(was.arc.start_deg, now.arc.start_deg);
        ends.end_deg = std::fmax(was.arc.start_deg, now.arc.start_deg);
        invalidate(obj, px::arc_bounds(ends));
    }
    if (was.arc.end_deg != now.arc.end_deg) {
        ends.start_deg = std::fmin(was.arc.end_deg, now.arc.end_deg);
        ends.end_deg = std::fmax(was.arc.end_deg, now.arc.end_deg);
        invalidate(obj, px::arc_bounds(ends));
    }
}

// A full-screen widget drawing straight into the frame from its draw event.
lv_obj_t* make_canvas_obj(lv_obj_t* parent, lv_event_cb_t cb, void* self) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, kSize, kSize);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, cb, LV_EVENT_DRAW_MAIN, self);
    return o;
}

class CometFace final : public Face {
public:
    void build(lv_obj_t* screen) override {
        screen_ = screen;
        lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

        tint_ = lv_obj_create(screen);
        lv_obj_remove_style_all(tint_);
        lv_obj_set_size(tint_, kSize, kSize);
        lv_obj_set_style_bg_opa(tint_, LV_OPA_TRANSP, 0);

        saver_ = make_screensaver(saver_name_, saver_rotate_s_);
        saver_->build(screen);
        ring_ = make_canvas_obj(screen, draw_ring_cb, this);
        sparks_layer_.build(screen);
        fireworks_.build(screen);
        rim_ = make_canvas_obj(screen, draw_rim_cb, this);

        readout_.build(screen);
    }

    Screensaver* screensaver() override { return saver_.get(); }

    void tick(const FaceModel& m, float dt) override {
        const uint32_t color = state_color(m.state, m.palette);
        ui::set_bg_color(screen_, m.palette.screen_bg);

        update_tint(m, color);
        update_ring(m, color, dt);
        update_sparks(dt);
        fireworks_.tick(m, dt);
        saver_->tick(m, dt);

        ArcLook rim;
        rim.arc.cx = rim.arc.cy = 119.5f;  // LVGL centered the 239 px rim half a pixel up-left
        rim.arc.r = 117.0f;
        rim.arc.half_w = 2.5f;
        if (m.snap.has_filament_color && m.state != FaceState::Error && m.state != FaceState::Idle &&
            m.state != FaceState::Offline) {
            rim.rgb = m.snap.filament_rgb;
            rim.opa = LV_OPA_COVER;
        }
        invalidate_change(rim_, rim_look_, rim);
        rim_look_ = rim;
        // Inside the ring while it shows; the whole screen less the rim otherwise.
        const float room = target_fill(m) >= 0.0f ? kRingRadius - kRingWidth / 2.0f : 114.0f;
        readout_.update(m, saver_->shows_clock(), room);
    }

private:
    enum { kTrack, kBody, kTail1, kTail2, kArcs };

    // Fraction of the ring filled for a state; negative hides the ring.
    float target_fill(const FaceModel& m) const {
        const PrinterSnapshot& s = m.snap;
        switch (m.state) {
            case FaceState::Printing: return s.progress;
            case FaceState::Heating: {
                const float work = work_fraction(s);
                if (work >= 0.0f) return work;
                const bool nozzle_first = s.nozzle_target > 0.0f &&
                    (s.bed_target <= 0.0f || s.nozzle_target - s.nozzle >= s.bed_target - s.bed);
                const float cur = nozzle_first ? s.nozzle : s.bed;
                const float tgt = nozzle_first ? s.nozzle_target : s.bed_target;
                const float from = 25.0f;
                return tgt > from ? std::fmax(0.0f, std::fmin(1.0f, (cur - from) / (tgt - from))) : 0.0f;
            }
            case FaceState::Attention: return 1.0f;
            case FaceState::Done: return 1.0f;
            case FaceState::Error: return -1.0f;
            case FaceState::Idle: return -1.0f;
            case FaceState::Offline: return -1.0f;
        }
        return -1.0f;
    }

    void update_tint(const FaceModel& m, uint32_t color) {
        lv_opa_t opa = LV_OPA_TRANSP;
        if (m.state == FaceState::Attention) opa = static_cast<lv_opa_t>(28 + 22 * std::sin(m.now_s * 3.0f));
        if (m.state == FaceState::Error) opa = 110;
        ui::set_bg_color(tint_, color);
        ui::set_bg_opa(tint_, opa);
    }

    void update_ring(const FaceModel& m, uint32_t color, float dt) {
        const float target = target_fill(m);
        ArcLook look[kArcs];
        Head head;
        if (target >= 0.0f) {
            // Ease toward the target so jumps in progress sweep instead of snapping.
            shown_ += (target - shown_) * std::fmin(1.0f, dt * 3.0f);
            const float end = shown_ * 360.0f;

            float pulse = 1.0f;
            if (m.state == FaceState::Attention) pulse = 0.65f + 0.35f * std::sin(m.now_s * 3.0f);
            if (m.state == FaceState::Heating) pulse = 0.8f + 0.2f * std::sin(m.now_s * 17.0f) * std::sin(m.now_s * 5.3f);
            const int opa = static_cast<int>(static_cast<lv_opa_t>(255.0f * pulse));

            const uint32_t deep = mix_rgb(color, m.palette.screen_bg, 0.45f);
            const uint32_t hot = mix_rgb(color, 0xFFFFFF, 0.45f);
            // The comet's bright tail only exists while the ring is moving; a full ring
            // (paused, done) is one even color.
            const bool comet = m.state == FaceState::Printing || m.state == FaceState::Heating;
            const float tip = std::fmax(end, 0.1f);

            look[kTrack] = {ring_arc(0.0f, 360.0f), m.palette.text, 18};
            look[kBody] = {ring_arc(0.0f, tip), comet ? deep : color, opa};
            if (comet) {
                look[kTail1] = {ring_arc(std::fmax(0.0f, end - 70.0f), tip), color, opa};
                look[kTail2] = {ring_arc(std::fmax(0.0f, end - 22.0f), tip), hot, opa};
            }

            // Head position: angle 0 is 12 o'clock, clockwise.
            const float rad = (end - 90.0f) * kPi / 180.0f;
            head_x_ = kCenter + std::cos(rad) * kRingRadius;
            head_y_ = kCenter + std::sin(rad) * kRingRadius;
            if (comet && shown_ > 0.005f) {
                // The head is a 14 px dot placed on whole pixels, as a widget would be.
                head.x = std::floor(head_x_ - kHeadRadius) + kHeadRadius;
                head.y = std::floor(head_y_ - kHeadRadius) + kHeadRadius;
                head.glow_rgb = color;
                head.opa = opa;
                spark_debt_ += dt * (m.state == FaceState::Heating ? 26.0f : 16.0f);
                while (spark_debt_ >= 1.0f) {
                    spark_debt_ -= 1.0f;
                    spawn_spark(rad, m.state == FaceState::Heating);
                }
            }
        } else {
            shown_ = 0.0f;
        }

        for (int i = 0; i < kArcs; i++) invalidate_change(ring_, look_[i], look[i]);
        if (!(head == head_)) {
            if (head_.opa) invalidate(ring_, head_.bounds());
            if (head.opa) invalidate(ring_, head.bounds());
        }
        for (int i = 0; i < kArcs; i++) look_[i] = look[i];
        head_ = head;
    }

    void spawn_spark(float rad, bool ember) {
        Particle& p = sparks_[next_spark_++ % kSparks];
        p.x = head_x_;
        p.y = head_y_;
        // Trail backward along the ring and drift inward; embers rise.
        const float tx = -std::sin(rad), ty = std::cos(rad);
        p.vx = -tx * 22.0f + (frand() - 0.5f) * 30.0f - std::cos(rad) * 10.0f;
        p.vy = -ty * 22.0f + (frand() - 0.5f) * 30.0f - std::sin(rad) * 10.0f - (ember ? 25.0f : 0.0f);
        p.life = 1.0f;
        p.rgb = ember ? 0xFFC070 : 0xFFFFFF;
    }

    void update_sparks(float dt) {
        sparks_layer_.clear();
        for (auto& p : sparks_) {
            if (p.life <= 0.0f) continue;
            p.life -= dt * 1.5f;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            if (p.life <= 0.0f) continue;
            // 3 px dots on whole pixels, as the widgets they replace were.
            sparks_layer_.add({std::floor(p.x - 1.0f) + 1.5f, std::floor(p.y - 1.0f) + 1.5f, 1.5f, p.rgb,
                               static_cast<int>(220.0f * p.life)});
        }
        sparks_layer_.commit();
    }

    // The comet's head: a white dot in a glow of the state color.
    struct Head {
        float x = 0.0f, y = 0.0f;
        uint32_t glow_rgb = 0;
        int opa = 0;  // 0: hidden
        // The falloff of LVGL's box shadow (width 26, spread 3) around the 14 px dot.
        static constexpr float kGlowFull = -4.0f, kGlowNone = 19.5f;
        bool operator==(const Head& o) const { return x == o.x && y == o.y && glow_rgb == o.glow_rgb && opa == o.opa; }
        px::Rect bounds() const {
            const float reach = kGlowNone + 1.0f;
            return {static_cast<int>(std::floor(x - reach)), static_cast<int>(std::floor(y - reach)),
                    static_cast<int>(std::ceil(x + reach)), static_cast<int>(std::ceil(y + reach))};
        }
    };

    static void draw_ring_cb(lv_event_t* e) {
        auto* self = static_cast<CometFace*>(lv_event_get_user_data(e));
        px::Target t;
        if (!px::target_for(lv_event_get_layer(e), &t)) return;
        for (const ArcLook& a : self->look_) px::arc(t, a.arc, a.rgb, a.opa);
        const Head& h = self->head_;
        if (h.opa) {
            px::glow(t, h.x, h.y, Head::kGlowFull, Head::kGlowNone, h.glow_rgb, h.opa);
            px::disc(t, h.x, h.y, kHeadRadius, 0xFFFFFF, LV_OPA_COVER);
        }
    }

    static void draw_rim_cb(lv_event_t* e) {
        auto* self = static_cast<CometFace*>(lv_event_get_user_data(e));
        px::Target t;
        if (!px::target_for(lv_event_get_layer(e), &t)) return;
        px::arc(t, self->rim_look_.arc, self->rim_look_.rgb, self->rim_look_.opa);
    }

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* tint_ = nullptr;
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* rim_ = nullptr;
    ArcLook look_[kArcs];
    ArcLook rim_look_;
    Head head_;
    Readout readout_;
    Particle sparks_[kSparks];
    fx::DotLayer sparks_layer_;
    fx::Fireworks fireworks_;
    std::unique_ptr<Screensaver> saver_;
    int next_spark_ = 0;
    float spark_debt_ = 0.0f;
    float shown_ = 0.0f, head_x_ = 0.0f, head_y_ = 0.0f;
};

}  // namespace

std::unique_ptr<Face> make_comet_face() { return std::make_unique<CometFace>(); }

}  // namespace knomi
