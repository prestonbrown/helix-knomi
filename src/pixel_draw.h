// SPDX-License-Identifier: GPL-3.0-or-later
//
// Direct anti-aliased drawing into an RGB565 buffer, for the shapes LVGL's software
// renderer draws slowly on the KNOMI: rings and arcs (LVGL masks every pixel of their
// bounding box), particle dots and their glow, and the Slosh liquid. Each primitive only
// visits the pixels it covers. No LVGL here; `layer_pixels.h` points a Target at the
// layer an LVGL draw event is rendering.
#pragma once

#include <cstdint>

namespace knomi::px {

struct Rect {
    int x1, y1, x2, y2;  // inclusive
};

// A window onto an RGB565 buffer: `area` is where the buffer sits in screen coordinates,
// `clip` the part of it that may be written. `swapped` buffers hold big-endian pixels.
struct Target {
    uint8_t* buf = nullptr;
    int stride = 0;  // bytes per row
    Rect area{0, 0, -1, -1};
    Rect clip{0, 0, -1, -1};
    bool swapped = false;

    uint16_t get(int x, int y) const;
    // Blends 0xRRGGBB over the pixel with alpha 0..255.
    void blend(int x, int y, uint32_t rgb, int alpha);
    // Blends a horizontal run [x1, x2] on row y, clipped.
    void span(int y, int x1, int x2, uint32_t rgb, int alpha);
};

// Width of a circle of radius `r` across the rows y0..y1 (relative to its center), where
// it is narrowest, less `margin` on each side; 0 when the rows leave the circle.
int chord_width(float r, float y0, float y1, float margin);

uint16_t to565(uint32_t rgb);
uint32_t from565(uint16_t c);

// A band of half-width `half_w` around the circle of radius `r` centered on (cx, cy), in
// pixel-edge coordinates (pixel i covers [i, i+1)). Angles are degrees clockwise from
// 12 o'clock. A span of 360 or more draws the full ring; a shorter one has round caps.
struct Arc {
    float cx = 120.0f, cy = 120.0f;
    float r = 100.0f, half_w = 9.0f;
    float start_deg = 0.0f, end_deg = 360.0f;
};
void arc(Target& t, const Arc& a, uint32_t rgb, int opa);

// Screen rectangle an arc (or the part of it between two angles) can touch.
Rect arc_bounds(const Arc& a);

// A filled anti-aliased disc of radius r.
void disc(Target& t, float cx, float cy, float r, uint32_t rgb, int opa);

// A soft halo: full strength out to radius r_full (negative to start fading at the
// center), easing to nothing at r_none.
void glow(Target& t, float cx, float cy, float r_full, float r_none, uint32_t rgb, int opa);

// An opaque column [x1, x2] x [y_top, y_bottom], shaded from `top` at y_top to `bottom` at
// y_bottom (LVGL's two-stop vertical gradient).
void column(Target& t, int x1, int x2, int y_top, int y_bottom, uint32_t top, uint32_t bottom);

// A line of the given width between two points, with round ends.
void line(Target& t, float x0, float y0, float x1, float y1, float width, uint32_t rgb, int opa);

}  // namespace knomi::px
