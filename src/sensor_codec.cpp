// SPDX-License-Identifier: GPL-3.0-or-later
#include "sensor_codec.h"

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

}  // namespace knomi
