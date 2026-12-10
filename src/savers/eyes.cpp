// SPDX-License-Identifier: GPL-3.0-or-later
//
// Eyes: a pair of flat eyes in the theme's primary color that blink, look around and react
// to the printer (a finished or failed print, a warm bed, the night, a bump of the
// toolhead). The character lives in eyes.h; this widget only draws it and its small clock.
// One full-screen object draws the frame straight into the layer; only the parts that
// moved are redrawn, each where it was and where it is now.
#include <string>

#include "../effects.h"
#include "../eyes.h"
#include "../eyes_draw.h"
#include "../layer_pixels.h"
#include "../screensaver.h"

LV_FONT_DECLARE(font_bold_18);
LV_FONT_DECLARE(font_big_64);

namespace knomi {

namespace {

class EyesSaver final : public Screensaver {
public:
    explicit EyesSaver(const SaverConfig& cfg) : setting_(cfg.eyes_look) {
        look_ = eyes::look_for_setting(setting_, fx::frand());
        eyes::Mood m;
        if (!cfg.eyes_mood.empty() && eyes::parse_mood(cfg.eyes_mood, &m)) director_.force(m);
    }

    // Peek fills the screen with a large clock over the eyes; otherwise the printer's name
    // stays above the saver's small clock.
    IdleReadout idle_readout() const override {
        return frame_.big_clock ? IdleReadout::Nothing : IdleReadout::NameOnly;
    }

    void tick(const FaceModel& m, float dt) override {
        // "any" picks a new look each time the saver comes up.
        if (m.state == FaceState::Idle && last_state_ != FaceState::Idle && setting_ == eyes::kAnyLook)
            look_ = eyes::look_for_setting(setting_, fx::frand(), look_);
        last_state_ = m.state;
        eyes::DirectorInput in;
        in.state = m.state;
        in.job = m.snap.job;
        in.bed_c = m.snap.bed;
        in.clock_s = m.clock_s;
        in.accel_x = m.accel_x;
        in.accel_y = m.accel_y;
        director_.update(in, dt);
        Screensaver::tick(m, dt);
    }

    void set_eyes_look(const std::string& setting) override {
        setting_ = setting;
        look_ = eyes::look_for_setting(setting_, fx::frand(), look_);
    }

protected:
    void on_build(lv_obj_t* root) override {
        canvas_ = lv_obj_create(root);
        lv_obj_remove_style_all(canvas_);
        lv_obj_set_size(canvas_, 240, 240);
        lv_obj_set_clickable(canvas_, false);
        lv_obj_add_event_cb(canvas_, draw_cb, LV_EVENT_DRAW_MAIN, this);

        clock_ = lv_label_create(root);
        lv_obj_set_style_text_align(clock_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(clock_, 240);
    }

    void animate(const FaceModel& m, float dt) override {
        const eyes::Frame next = animator_.step(director_.mood(), director_.mood_age_s(), dt, look_, true);
        const eyes::Colors colors = eyes::colors_for(m.palette);
        if (!drawn_ || !same_colors(colors, colors_)) {
            colors_ = colors;
            frame_ = next;
            drawn_ = true;
            lv_obj_invalidate(canvas_);
        } else {
            px::Rect dirty[2 * eyes::kRegionCount];
            const int n = eyes::advance(frame_, next, dirty);  // frame_ is what is on screen
            for (int i = 0; i < n; i++) invalidate(dirty[i]);
        }
        update_clock(m);
    }

private:
    static bool same_colors(const eyes::Colors& a, const eyes::Colors& b) {
        return a.eye == b.eye && a.pupil == b.pupil && a.sclera == b.sclera && a.heart == b.heart &&
               a.blush == b.blush && a.tear == b.tear;
    }

    void invalidate(const px::Rect& r) {
        if (r.x2 < r.x1) return;
        const lv_area_t a = px::to_lv(r);
        lv_obj_invalidate_area(canvas_, &a);
    }

    // Peek puts a large clock above the eyes; otherwise a small one sits under them.
    void update_clock(const FaceModel& m) {
        const bool hide = m.clock_text.empty();
        if (lv_obj_is_hidden(clock_) != hide) lv_obj_set_hidden(clock_, hide);
        if (hide) return;
        if (m.clock_text != clock_text_) {
            clock_text_ = m.clock_text;
            lv_label_set_text(clock_, clock_text_.c_str());
        }
        const bool big = frame_.big_clock;
        const bool asleep = director_.mood() == eyes::Mood::Asleep;
        if (big != big_ || asleep != dim_ || m.palette.text != text_rgb_ || !styled_) {
            big_ = big;
            dim_ = asleep;
            text_rgb_ = m.palette.text;
            styled_ = true;
            lv_obj_set_style_text_font(clock_, big ? &font_big_64 : &font_bold_18, 0);
            lv_obj_set_style_text_color(clock_, lv_color_hex(text_rgb_), 0);
            lv_obj_set_style_text_opa(clock_, big ? LV_OPA_COVER : (asleep ? LV_OPA_40 : LV_OPA_60), 0);
            lv_obj_set_y(clock_, big ? 40 : 194);
        }
    }

    static void draw_cb(lv_event_t* e) {
        auto* self = static_cast<EyesSaver*>(lv_event_get_user_data(e));
        px::Target t;
        if (!self->drawn_ || !px::target_for(lv_event_get_layer(e), &t)) return;
        eyes::draw(t, self->frame_, self->colors_);
    }

    std::string setting_;
    eyes::Look look_ = eyes::Look::Nozzle;
    eyes::Director director_{static_cast<uint32_t>(fx::frand() * 1e6f) + 1};
    eyes::Animator animator_{static_cast<uint32_t>(fx::frand() * 1e6f) + 1};
    eyes::Frame frame_;
    eyes::Colors colors_{};
    bool drawn_ = false;
    FaceState last_state_ = FaceState::Offline;

    lv_obj_t* canvas_ = nullptr;
    lv_obj_t* clock_ = nullptr;
    std::string clock_text_;
    bool big_ = false, dim_ = false, styled_ = false;
    uint32_t text_rgb_ = 0;
};

}  // namespace

std::unique_ptr<Screensaver> make_eyes_saver(const SaverConfig& cfg) { return std::make_unique<EyesSaver>(cfg); }

}  // namespace knomi
