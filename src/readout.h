// SPDX-License-Identifier: GPL-3.0-or-later
//
// The center of every face: one big reading for across the room, small print above and
// below it for people at the printer, and drawn glyphs (check, cross, pause) where a
// state has no number. Faces differ in what surrounds it, not in this.
#pragma once

#include <string>
#include <vector>

#include "face.h"

namespace knomi {

// One line of text. With a halo, dark copies sit one or two pixels off on each diagonal
// behind it, so it stays readable over a bright background such as Slosh's liquid.
class ReadoutLine {
public:
    void build(lv_obj_t* parent, const lv_font_t* font, int y, bool halo);
    void set_text(const char* text);
    void set_font(const lv_font_t* font);
    void set_width(int w);
    void set_y(int y);
    void set_color(uint32_t rgb, lv_opa_t opa);
    void set_scrolls(bool scrolls);
    const lv_font_t* font() const { return font_; }
    int y() const { return y_; }

private:
    lv_obj_t* label_ = nullptr;
    std::vector<lv_obj_t*> halo_;
    const lv_font_t* font_ = nullptr;
    int y_ = 0;
    int width_ = 0;
};

class Readout {
public:
    // `halo` puts a dark outline behind the text, for a face that draws behind it.
    void build(lv_obj_t* parent, bool halo = false);
    // `show_clock` false leaves the Idle clock digits off, for a screensaver that draws its own.
    // `room_r` is the radius of the clear circle the text must stay inside, from the center.
    void update(const FaceModel& m, bool show_clock, float room_r);

private:
    void show_glyph(int which, uint32_t color, lv_opa_t opa);  // 0 none, 1 check, 2 cross, 3 pause

    ReadoutLine top_;
    ReadoutLine big_;
    ReadoutLine sub1_;
    ReadoutLine sub2_;
    lv_obj_t* check_ = nullptr;
    lv_obj_t* cross_a_ = nullptr;
    lv_obj_t* cross_b_ = nullptr;
    lv_obj_t* pause_a_ = nullptr;
    lv_obj_t* pause_b_ = nullptr;
    enum class Layout { Normal, Glyph, Centered, Qr };
    void set_layout(Layout l);

    Layout layout_ = Layout::Normal;
    lv_obj_t* qr_box_ = nullptr;  // white quiet zone around the code
    lv_obj_t* qr_ = nullptr;
    std::string qr_text_;
};

void format_duration(char* out, size_t n, float seconds);  // "1h 12m", "8m", "45s"

}  // namespace knomi
