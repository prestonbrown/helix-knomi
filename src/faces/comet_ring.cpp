// SPDX-License-Identifier: GPL-3.0-or-later
//
// Comet ring: a thick progress ring whose bright head sheds sparks. The center stays calm
// for the readout. Heating turns the ring into a flickering ember arc, Needs you pulses
// the whole ring, Done fires bursts of particles, Idle shows drifting fireflies.
#include <cmath>
#include <cstdlib>

#include "../face.h"
#include "../readout.h"

namespace knomi {

namespace {

constexpr int kSize = 240;
constexpr int kCenter = kSize / 2;
constexpr int kRingWidth = 18;
constexpr int kRingRadius = 102;  // centerline
constexpr int kSparks = 28;
constexpr int kBurst = 72;
constexpr int kFlies = 22;
constexpr float kPi = 3.14159265f;

float frand() { return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); }

struct Particle {
    lv_obj_t* obj = nullptr;
    float x = 0, y = 0, vx = 0, vy = 0, life = 0, phase = 0, speed = 0, r = 0, a = 0;
};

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

lv_obj_t* make_arc(lv_obj_t* parent, int radius, int width) {
    lv_obj_t* a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, radius * 2 + width, radius * 2 + width);
    lv_obj_center(a);
    lv_arc_set_mode(a, LV_ARC_MODE_NORMAL);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_rotation(a, 270);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_clickable(a, false);
    return a;
}

void set_arc_span(lv_obj_t* a, float start_deg, float end_deg) {
    lv_arc_set_angles(a, static_cast<lv_value_precise_t>(start_deg), static_cast<lv_value_precise_t>(end_deg));
}

void set_arc_color(lv_obj_t* a, uint32_t rgb, lv_opa_t opa) {
    lv_obj_set_style_arc_color(a, lv_color_hex(rgb), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, opa, LV_PART_INDICATOR);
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

        for (auto& f : flies_) f.obj = make_dot(screen, 6);

        track_ = make_arc(screen, kRingRadius, kRingWidth);
        set_arc_span(track_, 0, 360);
        body_ = make_arc(screen, kRingRadius, kRingWidth);
        tail1_ = make_arc(screen, kRingRadius, kRingWidth);
        tail2_ = make_arc(screen, kRingRadius, kRingWidth);

        head_ = make_dot(screen, 14);
        lv_obj_set_style_shadow_width(head_, 26, 0);
        lv_obj_set_style_shadow_spread(head_, 3, 0);

        for (auto& p : sparks_) p.obj = make_dot(screen, 3);
        for (auto& p : burst_) p.obj = make_dot(screen, 4);

        rim_ = make_arc(screen, kCenter - 3, 5);
        set_arc_span(rim_, 0, 360);

        readout_.build(screen);
    }

    void tick(const FaceModel& m, float dt) override {
        const uint32_t color = state_color(m.state, m.palette);
        lv_obj_set_style_bg_color(screen_, lv_color_hex(m.palette.screen_bg), 0);

        update_tint(m, color);
        update_ring(m, color, dt);
        update_sparks(dt);
        update_burst(m, dt);
        update_flies(m, dt);

        if (m.snap.has_filament_color && m.state != FaceState::Error && m.state != FaceState::Idle &&
            m.state != FaceState::Offline) {
            lv_obj_set_hidden(rim_, false);
            set_arc_color(rim_, m.snap.filament_rgb, LV_OPA_COVER);
        } else {
            lv_obj_set_hidden(rim_, true);
        }
        readout_.update(m);
    }

private:
    // Fraction of the ring filled for a state; negative hides the ring.
    float target_fill(const FaceModel& m) const {
        const PrinterSnapshot& s = m.snap;
        switch (m.state) {
            case FaceState::Printing: return s.progress;
            case FaceState::Heating: {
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
        lv_obj_set_style_bg_color(tint_, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(tint_, opa, 0);
    }

    void update_ring(const FaceModel& m, uint32_t color, float dt) {
        const float target = target_fill(m);
        lv_obj_t* parts[] = {track_, body_, tail1_, tail2_, head_};
        if (target < 0.0f) {
            for (lv_obj_t* o : parts) lv_obj_set_hidden(o, true);
            shown_ = 0.0f;
            return;
        }
        for (lv_obj_t* o : parts) lv_obj_set_hidden(o, false);

        // Ease toward the target so jumps in progress sweep instead of snapping.
        shown_ += (target - shown_) * std::fmin(1.0f, dt * 3.0f);
        const float end = shown_ * 360.0f;

        set_arc_color(track_, m.palette.text, 18);
        lv_obj_set_style_arc_opa(track_, LV_OPA_TRANSP, LV_PART_MAIN);
        set_arc_color(track_, m.palette.text, 18);

        float pulse = 1.0f;
        if (m.state == FaceState::Attention) pulse = 0.65f + 0.35f * std::sin(m.now_s * 3.0f);
        if (m.state == FaceState::Heating) pulse = 0.8f + 0.2f * std::sin(m.now_s * 17.0f) * std::sin(m.now_s * 5.3f);
        const auto opa = [&](float f) { return static_cast<lv_opa_t>(255.0f * f * pulse); };

        const uint32_t deep = mix_rgb(color, m.palette.screen_bg, 0.45f);
        const uint32_t mid = color;
        const uint32_t hot = mix_rgb(color, 0xFFFFFF, 0.45f);

        set_arc_span(body_, 0, std::fmax(end, 0.1f));
        set_arc_color(body_, deep, opa(1.0f));
        // The comet's bright tail only exists while the ring is moving; a full ring
        // (paused, done) is one even color.
        const bool comet = m.state == FaceState::Printing || m.state == FaceState::Heating;
        lv_obj_set_hidden(tail1_, !comet);
        lv_obj_set_hidden(tail2_, !comet);
        if (!comet) set_arc_color(body_, mid, opa(1.0f));
        set_arc_span(tail1_, std::fmax(0.0f, end - 70.0f), std::fmax(end, 0.1f));
        set_arc_color(tail1_, mid, opa(1.0f));
        set_arc_span(tail2_, std::fmax(0.0f, end - 22.0f), std::fmax(end, 0.1f));
        set_arc_color(tail2_, hot, opa(1.0f));

        // Head position: angle 0 is 12 o'clock, clockwise.
        const float rad = (end - 90.0f) * kPi / 180.0f;
        head_x_ = kCenter + std::cos(rad) * kRingRadius;
        head_y_ = kCenter + std::sin(rad) * kRingRadius;
        const bool moving_head = m.state == FaceState::Printing || m.state == FaceState::Heating;
        if (moving_head && shown_ > 0.005f) {
            lv_obj_set_hidden(head_, false);
            lv_obj_set_pos(head_, static_cast<int>(head_x_) - 7, static_cast<int>(head_y_) - 7);
            lv_obj_set_style_bg_color(head_, lv_color_hex(0xFFFFFF), 0);
            lv_obj_set_style_shadow_color(head_, lv_color_hex(color), 0);
            lv_obj_set_style_shadow_opa(head_, opa(1.0f), 0);

            spark_debt_ += dt * (m.state == FaceState::Heating ? 26.0f : 16.0f);
            while (spark_debt_ >= 1.0f) {
                spark_debt_ -= 1.0f;
                spawn_spark(rad, m.state == FaceState::Heating);
            }
        } else {
            lv_obj_set_hidden(head_, true);
        }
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
        lv_obj_set_hidden(p.obj, false);
        lv_obj_set_style_bg_color(p.obj, lv_color_hex(ember ? 0xFFC070 : 0xFFFFFF), 0);
    }

    void update_sparks(float dt) {
        for (auto& p : sparks_) {
            if (p.life <= 0.0f) continue;
            p.life -= dt * 1.5f;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            if (p.life <= 0.0f) {
                lv_obj_set_hidden(p.obj, true);
                continue;
            }
            lv_obj_set_pos(p.obj, static_cast<int>(p.x) - 1, static_cast<int>(p.y) - 1);
            lv_obj_set_style_bg_opa(p.obj, static_cast<lv_opa_t>(220.0f * p.life), 0);
        }
    }

    void update_burst(const FaceModel& m, float dt) {
        if (m.state == FaceState::Done && m.state_age_s < 20.0f) {
            burst_timer_ -= dt;
            if (burst_timer_ <= 0.0f) {
                burst_timer_ = 0.7f + frand() * 0.8f;
                const float cx = 60.0f + frand() * 120.0f, cy = 50.0f + frand() * 80.0f;
                const lv_color_t c = lv_color_hsv_to_rgb(static_cast<uint16_t>(frand() * 359.0f), 70, 100);
                for (int i = 0; i < 24; i++) {
                    Particle& p = burst_[next_burst_++ % kBurst];
                    const float a = i / 24.0f * 2.0f * kPi;
                    const float v = 55.0f + frand() * 15.0f;
                    p.x = cx; p.y = cy; p.vx = std::cos(a) * v; p.vy = std::sin(a) * v; p.life = 1.0f;
                    lv_obj_set_style_bg_color(p.obj, c, 0);
                    lv_obj_set_hidden(p.obj, false);
                }
            }
        }
        for (auto& p : burst_) {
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

    void update_flies(const FaceModel& m, float dt) {
        const bool on = m.state == FaceState::Idle;
        if (on && !flies_seeded_) {
            for (auto& f : flies_) {
                f.a = frand() * 2.0f * kPi;
                f.r = 15.0f + frand() * 85.0f;
                f.speed = 0.15f + frand() * 0.35f;
                f.phase = frand() * 2.0f * kPi;
            }
            flies_seeded_ = true;
        }
        for (auto& f : flies_) {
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
            lv_obj_set_style_bg_color(f.obj, lv_color_hex(0xDCFF8C), 0);
            lv_obj_set_style_bg_opa(f.obj, static_cast<lv_opa_t>(255.0f * glow), 0);
            lv_obj_set_style_shadow_width(f.obj, 12, 0);
            lv_obj_set_style_shadow_color(f.obj, lv_color_hex(0xB8FF5A), 0);
            lv_obj_set_style_shadow_opa(f.obj, static_cast<lv_opa_t>(160.0f * glow), 0);
        }
    }

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* tint_ = nullptr;
    lv_obj_t* track_ = nullptr;
    lv_obj_t* body_ = nullptr;
    lv_obj_t* tail1_ = nullptr;
    lv_obj_t* tail2_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* rim_ = nullptr;
    Readout readout_;
    Particle sparks_[kSparks];
    Particle burst_[kBurst];
    Particle flies_[kFlies];
    int next_spark_ = 0, next_burst_ = 0;
    float spark_debt_ = 0.0f, burst_timer_ = 0.0f;
    float shown_ = 0.0f, head_x_ = 0.0f, head_y_ = 0.0f;
    bool flies_seeded_ = false;
};

}  // namespace

std::unique_ptr<Face> make_comet_face() { return std::make_unique<CometFace>(); }

}  // namespace knomi
