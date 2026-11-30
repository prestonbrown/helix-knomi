// SPDX-License-Identifier: GPL-3.0-or-later
#include "palette.h"

namespace knomi {

uint32_t mix_rgb(uint32_t a, uint32_t b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    auto ch = [&](int shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF);
        const float y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<uint32_t>(x + (y - x) * t + 0.5f) << shift;
    };
    return ch(16) | ch(8) | ch(0);
}

uint32_t ink_on(uint32_t c) {
    const float lum = (0.2126f * ((c >> 16) & 0xFF) + 0.7152f * ((c >> 8) & 0xFF) + 0.0722f * (c & 0xFF)) / 255.0f;
    return lum > 0.55f ? 0x111113 : 0xFFFFFF;
}

uint32_t state_color(FaceState s, const Palette& p) {
    constexpr uint32_t kHeatOrange = 0xFF7A2E;
    switch (s) {
        case FaceState::Printing: return p.primary;
        case FaceState::Done: return p.success;
        case FaceState::Attention: return p.warning;
        case FaceState::Error: return p.danger;
        case FaceState::Heating: return mix_rgb(kHeatOrange, p.warning, 0.25f);
        case FaceState::Idle: return p.info;
        case FaceState::Offline: return mix_rgb(p.text, p.screen_bg, 0.6f);
    }
    return p.primary;
}

}  // namespace knomi
