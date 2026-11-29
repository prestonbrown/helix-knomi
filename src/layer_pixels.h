// SPDX-License-Identifier: GPL-3.0-or-later
//
// Points a px::Target at the buffer an LVGL draw event is rendering into, so a widget's
// LV_EVENT_DRAW_MAIN handler can draw with pixel_draw.h in its place in the stacking order.
//
// This relies on LVGL running without an OS: the software renderer then executes each
// draw task as it is added, so everything drawn before this widget is already in the
// buffer and nothing drawn after it can land first.
#pragma once

#include "lvgl.h"
#include "pixel_draw.h"

static_assert(LV_USE_OS == LV_OS_NONE, "direct drawing needs LVGL's synchronous software renderer");

namespace knomi::px {

// False when the layer is not an RGB565 buffer this code can write.
inline bool target_for(lv_layer_t* layer, Target* out) {
    lv_draw_dispatch();  // finish anything still queued on this layer
    lv_draw_buf_t* b = layer->draw_buf;
    if (!b || !b->data) return false;
    const lv_color_format_t cf = static_cast<lv_color_format_t>(b->header.cf);
    if (cf != LV_COLOR_FORMAT_RGB565 && cf != LV_COLOR_FORMAT_RGB565_SWAPPED) return false;
    out->buf = b->data;
    out->stride = static_cast<int>(b->header.stride);
    out->area = {layer->buf_area.x1, layer->buf_area.y1, layer->buf_area.x2, layer->buf_area.y2};
    const lv_area_t& c = layer->_clip_area;
    out->clip = {c.x1, c.y1, c.x2, c.y2};
    out->swapped = cf == LV_COLOR_FORMAT_RGB565_SWAPPED;
    return true;
}

inline lv_area_t to_lv(const Rect& r) { return {r.x1, r.y1, r.x2, r.y2}; }

}  // namespace knomi::px
