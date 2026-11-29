// SPDX-License-Identifier: GPL-3.0-or-later
#include "effects.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "layer_pixels.h"

namespace knomi::fx {

namespace {

// Dots sit on whole pixels so a slow drift steps cleanly instead of shimmering.
float snap(float v) { return std::floor(v); }
}  // namespace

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

void DotLayer::build(lv_obj_t* parent) {
    obj_ = lv_obj_create(parent);
    lv_obj_remove_style_all(obj_);
    lv_obj_set_size(obj_, lv_obj_get_width(parent), lv_obj_get_height(parent));
    lv_obj_set_clickable(obj_, false);
    lv_obj_add_event_cb(obj_, draw_cb, LV_EVENT_DRAW_MAIN, this);
}

px::Rect DotLayer::bounds() const {
    px::Rect b{0, 0, -1, -1};
    bool any = false;
    for (const Dot& d : dots_) {
        const float reach = std::max(d.r, d.glow_opa > 0 ? d.glow_none : 0.0f) + 1.0f;
        const px::Rect r{static_cast<int>(std::floor(d.x - reach)), static_cast<int>(std::floor(d.y - reach)),
                         static_cast<int>(std::ceil(d.x + reach)), static_cast<int>(std::ceil(d.y + reach))};
        if (!any) b = r;
        b = {std::min(b.x1, r.x1), std::min(b.y1, r.y1), std::max(b.x2, r.x2), std::max(b.y2, r.y2)};
        any = true;
    }
    return b;
}

void DotLayer::commit() {
    const px::Rect now = bounds();
    if (last_.x1 <= last_.x2) {
        const lv_area_t a = px::to_lv(last_);
        lv_obj_invalidate_area(obj_, &a);
    }
    if (now.x1 <= now.x2) {
        const lv_area_t a = px::to_lv(now);
        lv_obj_invalidate_area(obj_, &a);
    }
    last_ = now;
}

void DotLayer::draw_cb(lv_event_t* e) {
    auto* self = static_cast<DotLayer*>(lv_event_get_user_data(e));
    px::Target t;
    if (self->dots_.empty() || !px::target_for(lv_event_get_layer(e), &t)) return;
    for (const Dot& d : self->dots_) {
        if (d.glow_opa > 0) px::glow(t, d.x, d.y, d.glow_full, d.glow_none, d.glow_rgb, d.glow_opa);
        px::disc(t, d.x, d.y, d.r, d.rgb, d.opa);
    }
}

void Fireworks::build(lv_obj_t* parent) { layer_.build(parent); }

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
                p.rgb = lv_color_to_u32(c) & 0xFFFFFF;
            }
        }
    }
    layer_.clear();
    for (auto& p : p_) {
        if (p.life <= 0.0f) continue;
        p.life -= dt * 0.8f;
        p.vy += 45.0f * dt;
        p.vx *= 1.0f - dt * 0.8f;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        if (p.life <= 0.0f || m.state != FaceState::Done) {
            p.life = 0.0f;
            continue;
        }
        layer_.add({snap(p.x), snap(p.y), 2.0f, p.rgb, static_cast<int>(255.0f * p.life)});
    }
    layer_.commit();
}

}  // namespace knomi::fx
