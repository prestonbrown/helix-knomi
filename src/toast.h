// SPDX-License-Identifier: GPL-3.0-or-later
//
// A short message in a pill near the bottom of the round screen, shown for a moment and
// faded out. Used to name the screensaver a swipe just picked.
#pragma once

#include "lvgl.h"

namespace knomi {

class Toast {
public:
    // Builds on `parent` (normally lv_layer_top()), hidden.
    void build(lv_obj_t* parent);
    void show(const char* text);
    void tick(float dt);

private:
    static constexpr float kHoldS = 1.6f;
    static constexpr float kFadeS = 0.35f;
    lv_obj_t* pill_ = nullptr;
    lv_obj_t* label_ = nullptr;
    float age_s_ = -1.0f;  // negative while hidden
};

}  // namespace knomi
