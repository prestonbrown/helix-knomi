// SPDX-License-Identifier: GPL-3.0-or-later
//
// Semantic color slots, matching HelixScreen's ThemePalette names so its theme can be
// mapped 1:1 (prestonbrown/helixscreen#2216). Colors are 0xRRGGBB.
#pragma once

#include <cstdint>

#include "face_state.h"

namespace knomi {

// The defaults are HelixScreen's default dark theme (config/themes/helixscreen.json there),
// so a unit without HelixScreen looks like one with it.
struct Palette {
    uint32_t primary = 0x3A7CC8;
    uint32_t secondary = 0x6A9CC8;
    uint32_t success = 0x5CB85C;
    uint32_t warning = 0xE8A83A;
    uint32_t danger = 0xD94848;
    uint32_t info = 0x3A7CC8;
    uint32_t screen_bg = 0x19191C;
    uint32_t text = 0xE8E8EC;
};

// The state color every face uses for its main mark. Heating has no slot of its own and
// takes a fixed warm orange pulled a quarter of the way toward the palette's warning.
uint32_t state_color(FaceState s, const Palette& p);

uint32_t mix_rgb(uint32_t a, uint32_t b, float t);  // t=0 -> a, t=1 -> b

// Text color that reads on `background`: near-black on light colors, white on dark ones.
uint32_t ink_on(uint32_t background);

}  // namespace knomi
