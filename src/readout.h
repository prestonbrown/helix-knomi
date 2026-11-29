// SPDX-License-Identifier: GPL-3.0-or-later
//
// The center of every face: one big reading for across the room, small print above and
// below it for people at the printer, and drawn glyphs (check, cross, pause) where a
// state has no number. Faces differ in what surrounds it, not in this.
#pragma once

#include <string>

#include "face.h"

namespace knomi {

class Readout {
public:
    void build(lv_obj_t* parent);
    // `show_clock` false leaves the Idle clock digits off, for a screensaver that draws its own.
    void update(const FaceModel& m, bool show_clock = true);

private:
    void show_glyph(int which, uint32_t color, lv_opa_t opa);  // 0 none, 1 check, 2 cross, 3 pause

    lv_obj_t* top_ = nullptr;
    lv_obj_t* big_ = nullptr;
    lv_obj_t* sub1_ = nullptr;
    lv_obj_t* sub2_ = nullptr;
    lv_obj_t* check_ = nullptr;
    lv_obj_t* cross_a_ = nullptr;
    lv_obj_t* cross_b_ = nullptr;
    lv_obj_t* pause_a_ = nullptr;
    lv_obj_t* pause_b_ = nullptr;
    enum class Layout { Normal, Centered, Qr };
    void set_layout(Layout l);

    Layout layout_ = Layout::Normal;
    lv_obj_t* qr_box_ = nullptr;  // white quiet zone around the code
    lv_obj_t* qr_ = nullptr;
    std::string qr_text_;
};

void format_duration(char* out, size_t n, float seconds);  // "1h 12m", "8m", "45s"

}  // namespace knomi
