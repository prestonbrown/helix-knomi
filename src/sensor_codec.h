// SPDX-License-Identifier: GPL-3.0-or-later
//
// The byte-level parts of the accelerometer and touch drivers that need no bus: register
// frames in, values out. The drivers in firmware/main only move bytes.
#pragma once

#include <cstdint>

namespace knomi {

// LIS2DW12 (STMicroelectronics). The sensor left-justifies each axis in a signed 16-bit
// word (14 bits of data in high-performance mode), so g = raw * full_scale / 32768.
enum class AccelRange { G2 = 0, G4 = 1 };  // value is the CTRL6 FS field

constexpr float full_scale_g(AccelRange r) { return r == AccelRange::G4 ? 4.0f : 2.0f; }

// OUT_X_L..OUT_Z_H as read: six bytes, little-endian per axis.
void decode_lis2dw12(const uint8_t bytes[6], AccelRange range, float out_g[3]);

// CST816S touch frame: registers 0x01..0x06 (gesture, finger count, X high, X low, Y high,
// Y low). The top two bits of the X-high byte are the event flag.
enum class TouchEvent : uint8_t { Down = 0, Up = 1, Contact = 2, None = 3 };

struct TouchFrame {
    bool down = false;  // a finger is on the glass
    int x = 0;
    int y = 0;
    uint8_t gesture = 0;
    uint8_t fingers = 0;
    TouchEvent event = TouchEvent::None;
};

constexpr uint8_t kGestureLongPress = 0x0C;

TouchFrame parse_cst816s(const uint8_t bytes[6]);

// Reports true once a finger has stayed down for hold_ms without a gap. A release (or a
// sample with no finger) restarts the count.
class LongPressTracker {
public:
    explicit LongPressTracker(uint32_t hold_ms) : hold_ms_(hold_ms) {}
    // Feed each sample with a monotonic millisecond timestamp. Returns true while the hold
    // is satisfied.
    bool update(bool down, uint32_t now_ms);
    void reset() { down_since_valid_ = false; }

private:
    uint32_t hold_ms_;
    bool down_since_valid_ = false;
    uint32_t down_since_ms_ = 0;
};

enum class Gesture { None, SwipeLeft, SwipeRight, LongPress };

// Turns touch samples into swipes and long presses from the coordinates, without the
// controller's own gesture codes. A swipe is reported at the lift: at least kSwipeMinPx
// across, mostly horizontal, within kSwipeMaxMs. A long press is reported once, while the
// finger is still down, after kLongPressMs within kSlopPx of where it landed.
class GestureTracker {
public:
    static constexpr int kSwipeMinPx = 60;
    static constexpr uint32_t kSwipeMaxMs = 800;
    static constexpr int kSlopPx = 15;
    static constexpr uint32_t kLongPressMs = 700;

    // Feed each sample with a monotonic millisecond timestamp.
    Gesture update(const TouchFrame& f, uint32_t now_ms);

private:
    bool down_ = false;
    bool moved_ = false;
    bool long_sent_ = false;
    int x0_ = 0, y0_ = 0, x_ = 0, y_ = 0;
    uint32_t t0_ = 0;
};

}  // namespace knomi
