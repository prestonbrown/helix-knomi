// SPDX-License-Identifier: GPL-3.0-or-later
//
// Draws one Eyes frame (eyes.h) into an RGB565 target, anti-aliased, in any of the four
// looks. No LVGL: the saver points a Target at its draw layer (layer_pixels.h), and the
// tests draw into a plain buffer.
#pragma once

#include <cstdint>

#include "eyes.h"
#include "palette.h"
#include "pixel_draw.h"

namespace knomi::eyes {

struct Colors {
    uint32_t eye, pupil, sclera, glint, heart, blush, tear;
};

// The theme's primary lifted toward white for the eyes, its text color for the whites.
Colors colors_for(const Palette& p);

// The separate parts of a frame (each eye with its brow, each blush, the drops, each z), in
// a fixed order, with the screen rectangle each can touch; an absent part has an empty rect.
constexpr int kRegionCount = 9;
void regions(const Frame& f, px::Rect out[kRegionCount]);

// Moves `shown` (the frame on screen) toward `next`: each part that changed, near enough,
// is copied over and both its old and new rects go to `out`. A part that changed too little
// keeps its old value, so slow drift adds up until it is worth a redraw. Returns how many
// rects it wrote; 0 means nothing needs redrawing.
int advance(Frame& shown, const Frame& next, px::Rect out[2 * kRegionCount]);

void draw(px::Target& t, const Frame& f, const Colors& c);

}  // namespace knomi::eyes
