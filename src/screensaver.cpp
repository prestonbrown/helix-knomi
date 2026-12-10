// SPDX-License-Identifier: GPL-3.0-or-later
#include "screensaver.h"

#include <cstring>
#include <vector>

namespace knomi {

void Screensaver::build(lv_obj_t* parent) {
    root_ = lv_obj_create(parent);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, 240, 240);
    lv_obj_set_clickable(root_, false);
    lv_obj_set_hidden(root_, true);
    on_build(root_);
}

void Screensaver::tick(const FaceModel& m, float dt) {
    const bool on = active_ && m.state == FaceState::Idle;
    if (lv_obj_is_hidden(root_) == on) lv_obj_set_hidden(root_, !on);
    if (on) animate(m, dt);
}

void Screensaver::set_opacity(lv_opa_t opa) {
    if (root_) lv_obj_set_style_opa(root_, opa, 0);
}

namespace {

// Owns every saver and shows one. With auto-rotate on, it fades to the next after the
// interval of Idle time; only Idle time counts, so a long print does not use up the
// interval. step() fades to a neighbor at once.
class RotatingSaver final : public Screensaver {
public:
    RotatingSaver(const SaverConfig& cfg, size_t start, bool auto_rotate)
        : interval_s_(cfg.rotate_interval_s), current_(start), auto_(auto_rotate) {
        savers_.push_back(make_fireflies_saver());
        savers_.push_back(make_starfield_saver());
        savers_.push_back(make_analog_saver());
        savers_.push_back(make_orbits_saver());
        savers_.push_back(make_eyes_saver(cfg));
    }

    void build(lv_obj_t* parent) override {
        for (auto& s : savers_) {
            s->build(parent);
            s->set_active(false);
        }
        savers_[current_]->set_active(true);
    }

    void tick(const FaceModel& m, float dt) override {
        if (m.state == FaceState::Idle) advance(dt);
        for (auto& s : savers_) s->tick(m, dt);
    }

    IdleReadout idle_readout() const override {
        return savers_[fading_ ? next_ : current_]->idle_readout();
    }

    bool step(int dir) override {
        if (fading_) finish_fade();
        const size_t n = savers_.size();
        begin_fade((current_ + n + (dir > 0 ? 1 : n - 1)) % n);
        return true;
    }

    bool select(const std::string& name) override {
        if (name == "rotate") {
            set_auto_rotate(true);
            return true;
        }
        for (size_t i = 0; i < savers_.size(); i++) {
            if (name != kSaverNames[i]) continue;
            auto_ = false;
            if (fading_) finish_fade();
            if (i != current_) begin_fade(i);
            return true;
        }
        return false;
    }

    void set_auto_rotate(bool on) override {
        auto_ = on;
        held_s_ = 0.0f;
    }

    const char* current_name() const override { return kSaverNames[fading_ ? next_ : current_]; }

    void set_eyes_look(const std::string& setting) override {
        for (auto& s : savers_) s->set_eyes_look(setting);
    }

protected:
    void on_build(lv_obj_t*) override {}
    void animate(const FaceModel&, float) override {}

private:
    void begin_fade(size_t to) {
        fading_ = true;
        fade_s_ = 0.0f;
        next_ = to;
        savers_[next_]->set_opacity(LV_OPA_TRANSP);
        savers_[next_]->set_active(true);
    }

    void finish_fade() {
        savers_[current_]->set_active(false);
        savers_[current_]->set_opacity(LV_OPA_COVER);
        savers_[next_]->set_opacity(LV_OPA_COVER);
        current_ = next_;
        fading_ = false;
        held_s_ = 0.0f;
    }

    void advance(float dt) {
        if (!fading_) {
            if (!auto_) return;
            held_s_ += dt;
            if (held_s_ < interval_s_) return;
            begin_fade((current_ + 1) % savers_.size());
        }
        fade_s_ += dt;
        const float f = fade_s_ >= kCrossfadeS ? 1.0f : fade_s_ / kCrossfadeS;
        savers_[current_]->set_opacity(static_cast<lv_opa_t>(255.0f * (1.0f - f)));
        savers_[next_]->set_opacity(static_cast<lv_opa_t>(255.0f * f));
        if (f >= 1.0f) finish_fade();
    }

    std::vector<std::unique_ptr<Screensaver>> savers_;
    float interval_s_;
    float held_s_ = 0.0f, fade_s_ = 0.0f;
    size_t current_ = 0, next_ = 0;
    bool auto_ = true;
    bool fading_ = false;
};

}  // namespace

const char* saver_title(const std::string& name) {
    if (name == "fireflies") return "Fireflies";
    if (name == "starfield") return "Starfield";
    if (name == "analog") return "Analog clock";
    if (name == "orbits") return "Orbits";
    if (name == "eyes") return "Eyes";
    return "Rotating all";
}

bool is_screensaver_name(const std::string& name) {
    if (name == "rotate") return true;
    for (const char* n : kSaverNames) if (name == n) return true;
    return false;
}

std::unique_ptr<Screensaver> make_screensaver(const SaverConfig& cfg) {
    for (int i = 0; i < kSaverCount; i++)
        if (cfg.name == kSaverNames[i]) return std::make_unique<RotatingSaver>(cfg, i, false);
    return std::make_unique<RotatingSaver>(cfg, 0, true);
}

}  // namespace knomi
