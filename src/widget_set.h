// SPDX-License-Identifier: GPL-3.0-or-later
//
// Style and text setters that do nothing when the value is unchanged. LVGL redraws a
// widget on every local style set and every label text set, even an identical one, and
// the faces set their whole look each frame; these keep a still widget from being redrawn.
#pragma once

#include <cstring>

#include "lvgl.h"

namespace knomi::ui {

inline void set_bg_color(lv_obj_t* o, uint32_t rgb) {
    const lv_color_t c = lv_color_hex(rgb);
    if (!lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, LV_PART_MAIN);
}

inline void set_bg_opa(lv_obj_t* o, lv_opa_t v) {
    if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) != v) lv_obj_set_style_bg_opa(o, v, LV_PART_MAIN);
}

inline void set_text_color(lv_obj_t* o, uint32_t rgb) {
    const lv_color_t c = lv_color_hex(rgb);
    if (!lv_color_eq(lv_obj_get_style_text_color(o, LV_PART_MAIN), c)) lv_obj_set_style_text_color(o, c, LV_PART_MAIN);
}

inline void set_text_opa(lv_obj_t* o, lv_opa_t v) {
    if (lv_obj_get_style_text_opa(o, LV_PART_MAIN) != v) lv_obj_set_style_text_opa(o, v, LV_PART_MAIN);
}

inline void set_text_font(lv_obj_t* o, const lv_font_t* f) {
    if (lv_obj_get_style_text_font(o, LV_PART_MAIN) != f) lv_obj_set_style_text_font(o, f, LV_PART_MAIN);
}

inline void set_line_color(lv_obj_t* o, uint32_t rgb) {
    const lv_color_t c = lv_color_hex(rgb);
    if (!lv_color_eq(lv_obj_get_style_line_color(o, LV_PART_MAIN), c)) lv_obj_set_style_line_color(o, c, LV_PART_MAIN);
}

inline void set_line_opa(lv_obj_t* o, lv_opa_t v) {
    if (lv_obj_get_style_line_opa(o, LV_PART_MAIN) != v) lv_obj_set_style_line_opa(o, v, LV_PART_MAIN);
}

inline void set_text(lv_obj_t* label, const char* text) {
    const char* now = lv_label_get_text(label);
    if (!now || std::strcmp(now, text) != 0) lv_label_set_text(label, text);
}

}  // namespace knomi::ui
