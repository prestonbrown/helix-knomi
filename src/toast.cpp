// SPDX-License-Identifier: GPL-3.0-or-later
#include "toast.h"

LV_FONT_DECLARE(font_bold_18);

namespace knomi {

void Toast::build(lv_obj_t* parent) {
    pill_ = lv_obj_create(parent);
    lv_obj_remove_style_all(pill_);
    lv_obj_set_size(pill_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(pill_, LV_ALIGN_BOTTOM_MID, 0, -34);
    lv_obj_set_style_bg_color(pill_, lv_color_hex(0x10161a), 0);
    lv_obj_set_style_bg_opa(pill_, LV_OPA_80, 0);
    lv_obj_set_style_radius(pill_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(pill_, 14, 0);
    lv_obj_set_style_pad_ver(pill_, 5, 0);
    lv_obj_set_clickable(pill_, false);
    label_ = lv_label_create(pill_);
    lv_obj_set_style_text_font(label_, &font_bold_18, 0);
    lv_obj_set_style_text_color(label_, lv_color_white(), 0);
    lv_obj_set_hidden(pill_, true);
}

void Toast::show(const char* text) {
    if (!pill_) return;
    lv_label_set_text(label_, text);
    lv_obj_set_style_opa(pill_, LV_OPA_COVER, 0);
    lv_obj_set_hidden(pill_, false);
    age_s_ = 0.0f;
}

void Toast::tick(float dt) {
    if (!pill_ || age_s_ < 0.0f) return;
    age_s_ += dt;
    if (age_s_ >= kHoldS + kFadeS) {
        lv_obj_set_hidden(pill_, true);
        age_s_ = -1.0f;
    } else if (age_s_ > kHoldS) {
        lv_obj_set_style_opa(pill_, static_cast<lv_opa_t>(255.0f * (1.0f - (age_s_ - kHoldS) / kFadeS)), 0);
    }
}

}  // namespace knomi
