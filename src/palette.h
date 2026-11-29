// SPDX-License-Identifier: GPL-3.0-or-later
//
// Semantic color slots, matching HelixScreen's ThemePalette names so its theme can be
// mapped 1:1 (prestonbrown/helixscreen#2216). Colors are 0xRRGGBB.
#pragma once

#include <cstdint>

#include "face_state.h"

namespace knomi {

struct Palette {
    uint32_t primary = 0x1FBF8F;
    uint32_t secondary = 0x4FD1B5;
    uint32_t success = 0x3DDC84;
    uint32_t warning = 0xFFB627;
    uint32_t danger = 0xFF4D4D;
    uint32_t info = 0x6F8CFF;
    uint32_t screen_bg = 0x07090B;
    uint32_t text = 0xFFFFFF;
};

// The state color every face uses for its main mark. Heating has no slot of its own and
// takes a fixed warm orange pulled a quarter of the way toward the palette's warning.
uint32_t state_color(FaceState s, const Palette& p);

uint32_t mix_rgb(uint32_t a, uint32_t b, float t);  // t=0 -> a, t=1 -> b

}  // namespace knomi
