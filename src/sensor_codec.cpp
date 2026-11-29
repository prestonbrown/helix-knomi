// SPDX-License-Identifier: GPL-3.0-or-later
#include "sensor_codec.h"

#include <cstdlib>

namespace knomi {

void decode_lis2dw12(const uint8_t bytes[6], AccelRange range, float out_g[3]) {
    const float lsb_g = full_scale_g(range) / 32768.0f;
    for (int i = 0; i < 3; ++i) {
        const auto raw = static_cast<int16_t>(static_cast<uint16_t>(bytes[2 * i]) |
                                              (static_cast<uint16_t>(bytes[2 * i + 1]) << 8));
        out_g[i] = static_cast<float>(raw) * lsb_g;
    }
}

TouchFrame parse_cst816s(const uint8_t bytes[6]) {
    TouchFrame f;
    f.gesture = bytes[0];
    f.fingers = bytes[1] & 0x0F;
    f.event = static_cast<TouchEvent>(bytes[2] >> 6);
    f.x = ((bytes[2] & 0x0F) << 8) | bytes[3];
    f.y = ((bytes[4] & 0x0F) << 8) | bytes[5];
    f.down = f.fingers > 0;
    return f;
}

bool LongPressTracker::update(bool down, uint32_t now_ms) {
    if (!down) {
        down_since_valid_ = false;
        return false;
    }
    if (!down_since_valid_) {
        down_since_valid_ = true;
        down_since_ms_ = now_ms;
    }
    return static_cast<uint32_t>(now_ms - down_since_ms_) >= hold_ms_;
}

Gesture GestureTracker::update(const TouchFrame& f, uint32_t now_ms) {
    if (f.down) {
        if (!down_) {
            down_ = true;
            moved_ = false;
            long_sent_ = false;
            x0_ = x_ = f.x;
            y0_ = y_ = f.y;
            t0_ = now_ms;
            return Gesture::None;
        }
        x_ = f.x;
        y_ = f.y;
        if (std::abs(x_ - x0_) > kSlopPx || std::abs(y_ - y0_) > kSlopPx) moved_ = true;
        if (!moved_ && !long_sent_ && now_ms - t0_ >= kLongPressMs) {
            long_sent_ = true;
            return Gesture::LongPress;
        }
        return Gesture::None;
    }
    if (!down_) return Gesture::None;
    down_ = false;
    if (long_sent_) return Gesture::None;
    const int dx = x_ - x0_, dy = y_ - y0_;
    if (now_ms - t0_ > kSwipeMaxMs || std::abs(dx) < kSwipeMinPx || std::abs(dx) < 2 * std::abs(dy))
        return Gesture::None;
    return dx > 0 ? Gesture::SwipeRight : Gesture::SwipeLeft;
}

}  // namespace knomi
