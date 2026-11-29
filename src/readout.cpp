// SPDX-License-Identifier: GPL-3.0-or-later
#include "readout.h"

#include <cmath>
#include <cstdio>

LV_FONT_DECLARE(font_big_84);
LV_FONT_DECLARE(font_bold_18);
LV_FONT_DECLARE(font_bold_14);

namespace knomi {

namespace {

lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font, int y) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 200);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, y);
    lv_label_set_text(l, "");
    return l;
}

lv_obj_t* make_line(lv_obj_t* parent, const lv_point_precise_t* pts, uint32_t n, int width) {
    lv_obj_t* l = lv_line_create(parent);
    lv_line_set_points(l, pts, n);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_set_hidden(l, true);
    return l;
}

lv_obj_t* make_bar(lv_obj_t* parent, int x) {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 16, 60);
    lv_obj_set_style_radius(b, 5, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_align(b, LV_ALIGN_CENTER, x, -14);
    lv_obj_set_hidden(b, true);
    return b;
}

const lv_point_precise_t kCheck[] = {{88, 104}, {110, 128}, {154, 82}};
const lv_point_precise_t kCrossA[] = {{94, 76}, {146, 128}};
const lv_point_precise_t kCrossB[] = {{146, 76}, {94, 128}};

void set_text_color(lv_obj_t* l, uint32_t rgb, lv_opa_t opa) {
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    lv_obj_set_style_text_opa(l, opa, 0);
}

}  // namespace

void format_duration(char* out, size_t n, float seconds) {
    const int s = static_cast<int>(seconds + 0.5f);
    if (s >= 3600) snprintf(out, n, "%dh %02dm", s / 3600, (s % 3600) / 60);
    else if (s >= 60) snprintf(out, n, "%dm", s / 60);
    else snprintf(out, n, "%ds", s);
}

void Readout::build(lv_obj_t* parent) {
    top_ = make_label(parent, &font_bold_14, -58);
    big_ = make_label(parent, &font_big_84, -2);
    lv_obj_set_width(big_, 236);  // "22:18" at 84 px is wider than the small-print column
    sub1_ = make_label(parent, &font_bold_14, 52);
    sub2_ = make_label(parent, &font_bold_14, 72);
    // The circle is narrow this low; long messages scroll instead of being cut off.
    for (lv_obj_t* l : {sub1_, sub2_}) {
        lv_obj_set_width(l, 170);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    }
    // The circle is narrow this low; long messages scroll instead of being cut off.
    for (lv_obj_t* l : {sub1_, sub2_}) {
        lv_obj_set_width(l, 170);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    }
    check_ = make_line(parent, kCheck, 3, 14);
    cross_a_ = make_line(parent, kCrossA, 2, 14);
    cross_b_ = make_line(parent, kCrossB, 2, 14);
    pause_a_ = make_bar(parent, -16);
    pause_b_ = make_bar(parent, 16);
}

void Readout::show_glyph(int which, uint32_t color, lv_opa_t opa) {
    lv_obj_t* all[] = {check_, cross_a_, cross_b_, pause_a_, pause_b_};
    for (lv_obj_t* o : all) lv_obj_set_hidden(o, true);
    auto line = [&](lv_obj_t* o) {
        lv_obj_set_hidden(o, false);
        lv_obj_set_style_line_color(o, lv_color_hex(color), 0);
        lv_obj_set_style_line_opa(o, opa, 0);
    };
    auto bar = [&](lv_obj_t* o) {
        lv_obj_set_hidden(o, false);
        lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(o, opa, 0);
    };
    if (which == 1) line(check_);
    if (which == 2) { line(cross_a_); line(cross_b_); }
    if (which == 3) { bar(pause_a_); bar(pause_b_); }
}

void Readout::update(const FaceModel& m, bool show_clock) {
    const PrinterSnapshot& s = m.snap;
    const uint32_t text = m.palette.text;
    char big[16] = "", top[48] = "", sub1[64] = "", sub2[64] = "";
    int glyph = 0;
    lv_opa_t glyph_opa = LV_OPA_COVER;

    switch (m.state) {
        case FaceState::Printing: {
            snprintf(big, sizeof big, "%d%%", static_cast<int>(s.progress * 100.0f));
            const float left = time_left_s(s);
            if (left >= 0.0f) {
                char d[24];
                format_duration(d, sizeof d, left);
                snprintf(top, sizeof top, "%s left", d);
            }
            if (s.layer_total > 0) snprintf(sub1, sizeof sub1, "Layer %d / %d", s.layer, s.layer_total);
            if (left >= 0.0f && !m.clock_text.empty()) snprintf(sub2, sizeof sub2, "%s", m.clock_text.c_str());
            break;
        }
        case FaceState::Heating: {
            // Show whichever heater is furthest from its target, as a fraction of the climb.
            const bool nozzle_first = s.nozzle_target > 0.0f &&
                (s.bed_target <= 0.0f || s.nozzle_target - s.nozzle >= s.bed_target - s.bed);
            const float cur = nozzle_first ? s.nozzle : s.bed;
            snprintf(top, sizeof top, nozzle_first ? "HEATING NOZZLE" : "HEATING BED");
            snprintf(big, sizeof big, "%d\xC2\xB0", static_cast<int>(std::lround(cur)));
            snprintf(sub1, sizeof sub1, "target %d\xC2\xB0", static_cast<int>(nozzle_first ? s.nozzle_target : s.bed_target));
            snprintf(sub2, sizeof sub2, nozzle_first ? "bed %d / %d\xC2\xB0" : "nozzle %d / %d\xC2\xB0",
                     static_cast<int>(std::lround(nozzle_first ? s.bed : s.nozzle)),
                     static_cast<int>(nozzle_first ? s.bed_target : s.nozzle_target));
            break;
        }
        case FaceState::Attention:
            glyph = 3;
            glyph_opa = static_cast<lv_opa_t>(190 + 65 * std::sin(m.now_s * 3.0f));
            snprintf(sub1, sizeof sub1, "PAUSED");
            snprintf(sub2, sizeof sub2, "%s", s.message.empty() ? "Needs you" : s.message.c_str());
            break;
        case FaceState::Error:
            glyph = 2;
            snprintf(sub1, sizeof sub1, "SHUTDOWN");
            snprintf(sub2, sizeof sub2, "%s", s.message.c_str());
            break;
        case FaceState::Done: {
            glyph = 1;
            char d[24];
            format_duration(d, sizeof d, s.print_duration_s);
            snprintf(sub1, sizeof sub1, "DONE \xC2\xB7 %s", d);
            snprintf(sub2, sizeof sub2, "bed %d\xC2\xB0", static_cast<int>(std::lround(s.bed)));
            break;
        }
        case FaceState::Idle:
            if (show_clock) snprintf(big, sizeof big, "%s", m.clock_text.c_str());
            snprintf(sub1, sizeof sub1, "%s", s.printer_name.c_str());
            break;
        case FaceState::Offline:
            snprintf(sub1, sizeof sub1, "No printer");
            snprintf(sub2, sizeof sub2, "%s", s.host.c_str());
            break;
    }

    lv_label_set_text(top_, top);
    lv_label_set_text(big_, big);
    lv_label_set_text(sub1_, sub1);
    lv_label_set_text(sub2_, sub2);
    set_text_color(top_, text, 200);
    set_text_color(big_, text, m.state == FaceState::Idle ? 220 : LV_OPA_COVER);
    set_text_color(sub1_, text, glyph ? LV_OPA_COVER : 200);
    set_text_color(sub2_, text, 150);
    lv_obj_set_style_text_font(sub1_, glyph ? &font_bold_18 : &font_bold_14, 0);
    show_glyph(glyph, text, glyph_opa);
}

}  // namespace knomi
