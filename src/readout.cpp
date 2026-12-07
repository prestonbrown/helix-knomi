// SPDX-License-Identifier: GPL-3.0-or-later
#include "readout.h"

#include <cmath>
#include <cstdio>

#include "pixel_draw.h"
#include "widget_set.h"

LV_FONT_DECLARE(font_big_84);
LV_FONT_DECLARE(font_big_64);
LV_FONT_DECLARE(font_bold_18);
LV_FONT_DECLARE(font_bold_14);

namespace knomi {

namespace {

constexpr int kQrBox = 116;
constexpr int kQrMargin = 7;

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
    lv_obj_set_size(b, 16, 50);
    lv_obj_set_style_radius(b, 5, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_align(b, LV_ALIGN_CENTER, x, -33);
    lv_obj_set_hidden(b, true);
    return b;
}

// The glyphs sit above center, so the lines under them are low enough to be wide.
const lv_point_precise_t kCheck[] = {{88, 88}, {110, 112}, {154, 66}};
const lv_point_precise_t kCrossA[] = {{94, 60}, {146, 112}};
const lv_point_precise_t kCrossB[] = {{146, 60}, {94, 112}};

constexpr int kTextMargin = 3;          // clear pixels between a line and the edge of its room
constexpr float kDigitHalfHeight = 0.36f;  // half a digit's height, as a share of the font size
constexpr uint32_t kHaloRgb = 0x000000;

int text_width(const char* text, const lv_font_t* font) {
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

// The width a line of `font` centered at `y` has inside a circle of radius `r`.
int room_width(float r, int y, const lv_font_t* font) {
    const float half = lv_font_get_line_height(font) / 2.0f;
    return px::chord_width(r, y - half, y + half, kTextMargin);
}

}  // namespace

void ReadoutLine::build(lv_obj_t* parent, const lv_font_t* font, int y, bool halo) {
    auto make = [&] {
        lv_obj_t* l = lv_label_create(parent);
        lv_obj_set_style_text_font(l, font, 0);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(l, "");
        return l;
    };
    // Created first, so they draw behind the line.
    if (halo) {
        for (int i = 0; i < 4; i++) {
            lv_obj_t* h = make();
            ui::set_text_color(h, kHaloRgb);
            halo_.push_back(h);
        }
    }
    label_ = make();
    font_ = font;
    set_width(200);
    y_ = y + 1;
    set_y(y);
}

void ReadoutLine::set_text(const char* text) {
    ui::set_text(label_, text);
    for (lv_obj_t* h : halo_) ui::set_text(h, text);
}

void ReadoutLine::set_font(const lv_font_t* font) {
    if (font == font_) return;
    font_ = font;
    ui::set_text_font(label_, font);
    for (lv_obj_t* h : halo_) ui::set_text_font(h, font);
    const int y = y_;
    y_ = y + 1;
    set_y(y);  // the halo's offset grows with the font
}

void ReadoutLine::set_width(int w) {
    if (w == width_) return;
    width_ = w;
    lv_obj_set_width(label_, w);
    for (lv_obj_t* h : halo_) lv_obj_set_width(h, w);
}

void ReadoutLine::set_y(int y) {
    if (y == y_) return;
    y_ = y;
    lv_obj_align(label_, LV_ALIGN_CENTER, 0, y);
    const int d = lv_font_get_line_height(font_) > 40 ? 2 : 1;
    for (size_t i = 0; i < halo_.size(); i++) {
        lv_obj_align(halo_[i], LV_ALIGN_CENTER, i & 1 ? d : -d, y + (i & 2 ? d : -d));
    }
}

void ReadoutLine::set_color(uint32_t rgb, lv_opa_t opa) {
    ui::set_text_color(label_, rgb);
    // Over a halo, see-through text would show the dark copies through it: the line is drawn
    // solid and `opa` only fades the halo.
    ui::set_text_opa(label_, halo_.empty() ? opa : static_cast<lv_opa_t>(LV_OPA_COVER));
    for (lv_obj_t* h : halo_) ui::set_text_opa(h, opa);
}

void ReadoutLine::set_scrolls(bool scrolls) {
    const lv_label_long_mode_t mode = scrolls ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR : LV_LABEL_LONG_MODE_WRAP;
    if (lv_label_get_long_mode(label_) == mode) return;
    lv_label_set_long_mode(label_, mode);
    for (lv_obj_t* h : halo_) lv_label_set_long_mode(h, mode);
}

void format_duration(char* out, size_t n, float seconds) {
    const int s = static_cast<int>(seconds + 0.5f);
    if (s >= 3600) snprintf(out, n, "%dh %02dm", s / 3600, (s % 3600) / 60);
    else if (s >= 60) snprintf(out, n, "%dm", s / 60);
    else snprintf(out, n, "%ds", s);
}

void Readout::build(lv_obj_t* parent, bool halo) {
    top_.build(parent, &font_bold_14, -58, halo);
    big_.build(parent, &font_big_84, -2, halo);
    big_.set_width(236);
    sub1_.build(parent, &font_bold_14, 52, halo);
    sub2_.build(parent, &font_bold_14, 72, halo);
    // A small line wider than the circle at its height scrolls instead of being cut off.
    for (ReadoutLine* l : {&top_, &sub1_, &sub2_}) l->set_scrolls(true);
    check_ = make_line(parent, kCheck, 3, 14);
    cross_a_ = make_line(parent, kCrossA, 2, 14);
    cross_b_ = make_line(parent, kCrossB, 2, 14);
    pause_a_ = make_bar(parent, -16);
    pause_b_ = make_bar(parent, 16);

    qr_box_ = lv_obj_create(parent);
    lv_obj_remove_style_all(qr_box_);
    lv_obj_set_size(qr_box_, kQrBox, kQrBox);
    lv_obj_align(qr_box_, LV_ALIGN_CENTER, 0, -4);
    lv_obj_set_style_bg_color(qr_box_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(qr_box_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(qr_box_, 8, 0);
    lv_obj_set_clickable(qr_box_, false);
    qr_ = lv_qrcode_create(qr_box_);
    lv_qrcode_set_size(qr_, kQrBox - 2 * kQrMargin);
    lv_qrcode_set_dark_color(qr_, lv_color_black());
    lv_qrcode_set_light_color(qr_, lv_color_white());
    lv_obj_center(qr_);
    lv_obj_set_hidden(qr_box_, true);
}

void Readout::set_layout(Layout l) {
    if (l == layout_) return;
    layout_ = l;
    // Normal: number in the middle, small print above and below. Glyph: a drawn glyph above
    // center, its title and detail under it. Centered: no number, so the two small lines move
    // to the middle. Qr: a code in the middle, a title above, a hint below.
    top_.set_y(l == Layout::Qr ? -76 : -58);
    sub1_.set_y(l == Layout::Centered ? -14 : l == Layout::Glyph ? 10 : 52);
    sub2_.set_y(l == Layout::Centered ? 14 : l == Layout::Glyph ? 31 : l == Layout::Qr ? 70 : 72);
    lv_obj_set_hidden(qr_box_, l != Layout::Qr);
}

void Readout::show_glyph(int which, uint32_t color, lv_opa_t opa) {
    lv_obj_t* all[] = {check_, cross_a_, cross_b_, pause_a_, pause_b_};
    auto line = [&](lv_obj_t* o) {
        lv_obj_set_hidden(o, false);
        ui::set_line_color(o, color);
        ui::set_line_opa(o, opa);
    };
    auto bar = [&](lv_obj_t* o) {
        lv_obj_set_hidden(o, false);
        ui::set_bg_color(o, color);
        ui::set_bg_opa(o, opa);
    };
    for (lv_obj_t* o : all) {
        const bool shown = (which == 1 && o == check_) || (which == 2 && (o == cross_a_ || o == cross_b_)) ||
                           (which == 3 && (o == pause_a_ || o == pause_b_));
        if (!shown) lv_obj_set_hidden(o, true);
    }
    if (which == 1) line(check_);
    if (which == 2) { line(cross_a_); line(cross_b_); }
    if (which == 3) { bar(pause_a_); bar(pause_b_); }
}

void Readout::update(const FaceModel& m, bool show_clock, float room_r) {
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
            if (!is_heating_phase(s.phase) && (in_start_phase(s) || busy_outside_print(s))) {
                // A start phase that does not wait on a heater, or work outside a print: its
                // name, its own progress when HelixScreen knows it, else the nozzle.
                snprintf(top, sizeof top, "%s", in_start_phase(s) ? phase_label(s.phase) : "BUSY");
                if (s.phase_progress >= 0) snprintf(big, sizeof big, "%d%%", s.phase_progress);
                else snprintf(big, sizeof big, "%d\xC2\xB0", static_cast<int>(std::lround(s.nozzle)));
                snprintf(sub1, sizeof sub1, "%s", !s.phase_message.empty() ? s.phase_message.c_str()
                                                  : in_start_phase(s)       ? ""
                                                                            : s.printer_name.c_str());
                if (s.phase_left_s >= 0.0f) {
                    char d[24];
                    format_duration(d, sizeof d, s.phase_left_s);
                    snprintf(sub2, sizeof sub2, "print in %s", d);
                }
                break;
            }
            const bool ready = at_temperature(s);
            // Climbing: the heater furthest from its target. At temperature: the nozzle when it
            // has a target, so the big number does not flip between heaters as they settle.
            const bool nozzle_first = s.nozzle_target > 0.0f &&
                (ready || s.bed_target <= 0.0f || s.nozzle_target - s.nozzle >= s.bed_target - s.bed);
            const float cur = nozzle_first ? s.nozzle : s.bed;
            if (in_start_phase(s)) snprintf(top, sizeof top, "%s", phase_label(s.phase));
            else snprintf(top, sizeof top, ready ? "AT TEMP" : nozzle_first ? "HEATING NOZZLE" : "HEATING BED");
            snprintf(big, sizeof big, "%d\xC2\xB0", static_cast<int>(std::lround(cur)));
            snprintf(sub1, sizeof sub1, "target %d\xC2\xB0", static_cast<int>(nozzle_first ? s.nozzle_target : s.bed_target));
            // The other heater, kept short: the circle is narrow this low.
            const float other = nozzle_first ? s.bed : s.nozzle;
            const float other_target = nozzle_first ? s.bed_target : s.nozzle_target;
            const char* name = nozzle_first ? "bed" : "nozzle";
            if (other_target <= 0.0f)
                sub2[0] = '\0';
            else if (std::fabs(other - other_target) <= kAtTempMarginC)
                snprintf(sub2, sizeof sub2, "%s %d\xC2\xB0", name, static_cast<int>(std::lround(other)));
            else
                snprintf(sub2, sizeof sub2, "%s %d/%d\xC2\xB0", name, static_cast<int>(std::lround(other)),
                         static_cast<int>(other_target));
            if (in_start_phase(s) && s.phase_left_s >= 0.0f) {
                char d[24];
                format_duration(d, sizeof d, s.phase_left_s);
                snprintf(sub2, sizeof sub2, "print in %s", d);
            }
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

    const bool qr = m.state == FaceState::Offline && !m.setup.qr.empty();
    if (qr) {
        snprintf(top, sizeof top, "%s", m.setup.title.c_str());
        sub1[0] = '\0';
        snprintf(sub2, sizeof sub2, "%s", m.setup.hint.c_str());
        if (m.setup.qr != qr_text_) {
            qr_text_ = m.setup.qr;
            lv_qrcode_update(qr_, qr_text_.data(), static_cast<uint32_t>(qr_text_.size()));
        }
    }
    const bool centered = m.state == FaceState::Offline;
    set_layout(qr ? Layout::Qr : centered ? Layout::Centered : glyph ? Layout::Glyph : Layout::Normal);

    top_.set_text(top);
    big_.set_text(big);
    sub1_.set_text(sub1);
    sub2_.set_text(sub2);
    top_.set_color(text, 200);
    big_.set_color(text, m.state == FaceState::Idle ? 220 : LV_OPA_COVER);
    sub1_.set_color(text, glyph ? LV_OPA_COVER : 200);
    sub2_.set_color(text, 150);

    // The big number steps down a size when it would reach the edge of the room.
    const int big_room = px::chord_width(room_r, big_.y() - 84 * kDigitHalfHeight, big_.y() + 84 * kDigitHalfHeight, 1);
    big_.set_font(text_width(big, &font_big_84) > big_room ? &font_big_64 : &font_big_84);
    // The lead small line is larger in the glyph and centered layouts, unless that does not fit.
    const lv_font_t* sub1_font = glyph || layout_ == Layout::Centered ? &font_bold_18 : &font_bold_14;
    if (sub1_font == &font_bold_18 && text_width(sub1, sub1_font) > room_width(room_r, sub1_.y(), sub1_font))
        sub1_font = &font_bold_14;
    sub1_.set_font(sub1_font);
    // The setup screens draw no ring or rim, and their title and hint sit clear of the edge.
    for (ReadoutLine* l : {&top_, &sub1_, &sub2_})
        l->set_width(layout_ == Layout::Qr ? 200 : room_width(room_r, l->y(), l->font()));
    show_glyph(glyph, text, glyph_opa);
}

}  // namespace knomi
