// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>

#include "accel_filter.h"
#include "check.h"
#include "sensor_codec.h"

using namespace knomi;

namespace {

constexpr float kDt = 0.01f;  // 100 Hz

float run(AxisFilter& f, float raw, float seconds) {
    float out = 0.0f;
    for (float t = 0; t < seconds; t += kDt) out = f.update(raw, kDt);
    return out;
}

}  // namespace

TEST("a tilted mount at rest reads zero") {
    AxisFilter f;
    CHECK(f.update(0.35f, kDt) == 0.0f);
    CHECK(std::fabs(run(f, 0.35f, 3.0f)) < 1e-4f);
}

TEST("a short push passes through, then the output returns to zero") {
    AxisFilter f;
    run(f, 0.35f, 3.0f);
    float peak = 0.0f;
    for (float t = 0; t < 0.3f; t += kDt) peak = std::fmax(peak, f.update(0.35f + 0.5f, kDt));
    CHECK(peak > 0.35f);
    CHECK(std::fabs(run(f, 0.35f, 6.0f)) < 0.01f);
}

TEST("a push in the other direction reads negative") {
    AxisFilter f;
    run(f, 0.0f, 2.0f);
    CHECK(run(f, -0.4f, 0.3f) < -0.2f);
}

TEST("a push is not absorbed into gravity while it lasts") {
    AxisFilter f;
    run(f, 0.0f, 2.0f);
    run(f, 0.4f, 0.5f);
    CHECK(f.baseline() < 0.05f);
}

TEST("a re-tilted mount converges back to zero") {
    AxisFilter f;
    run(f, 0.0f, 2.0f);
    CHECK(std::fabs(run(f, 0.5f, 40.0f)) < 0.02f);
}

TEST("output is clamped") {
    AccelFilterConfig c;
    c.clamp_g = 0.5f;
    c.smooth_tau_s = 0.0f;
    AxisFilter f(c);
    run(f, 0.0f, 1.0f);
    CHECK(f.update(3.0f, kDt) == 0.5f);
    CHECK(f.update(-3.0f, kDt) == -0.5f);
}

TEST("noise inside the deadband reads zero") {
    AxisFilter f;
    run(f, 0.0f, 2.0f);
    float worst = 0.0f;
    for (int i = 0; i < 200; ++i) worst = std::fmax(worst, std::fabs(f.update((i % 2) ? 0.006f : -0.006f, kDt)));
    CHECK(worst == 0.0f);
}

TEST("axis mapping picks, flips and tolerates a bad index") {
    const float raw[3] = {0.1f, 0.2f, 0.9f};
    AxisMap m;
    Accel2 a = map_axes(raw, m);
    CHECK(a.x == 0.1f && a.y == 0.2f);
    m.axis_x = 1;
    m.sign_x = -1.0f;
    m.axis_y = 2;
    a = map_axes(raw, m);
    CHECK(a.x == -0.2f && a.y == 0.9f);
    m.axis_y = 7;
    CHECK(map_axes(raw, m).y == 0.0f);
}

TEST("AccelFilter zeroes both mapped axes at rest and reports a push on x only") {
    AccelFilter f;
    const float rest[3] = {0.1f, -0.3f, 0.95f};
    Accel2 a;
    for (int i = 0; i < 300; ++i) a = f.update(rest, AxisMap{}, kDt);
    CHECK(std::fabs(a.x) < 1e-3f && std::fabs(a.y) < 1e-3f);
    const float push[3] = {0.6f, -0.3f, 0.95f};
    for (int i = 0; i < 20; ++i) a = f.update(push, AxisMap{}, kDt);
    CHECK(a.x > 0.2f);
    CHECK(std::fabs(a.y) < 1e-3f);
}

TEST("LIS2DW12 decode scales by range and honors sign") {
    // X = +0x4000 (half scale), Y = -0x4000, Z = 0.
    const uint8_t b[6] = {0x00, 0x40, 0x00, 0xC0, 0x00, 0x00};
    float g[3];
    decode_lis2dw12(b, AccelRange::G2, g);
    CHECK(g[0] == 1.0f && g[1] == -1.0f && g[2] == 0.0f);
    decode_lis2dw12(b, AccelRange::G4, g);
    CHECK(g[0] == 2.0f && g[1] == -2.0f);
}

TEST("CST816S frame parses position, event and finger count") {
    // Gesture 0, one finger, event Contact (2) with X = 0x0AB, Y = 0x0CD.
    const uint8_t b[6] = {0x00, 0x01, 0x80, 0xAB, 0x00, 0xCD};
    TouchFrame f = parse_cst816s(b);
    CHECK(f.down && f.fingers == 1);
    CHECK(f.x == 0xAB && f.y == 0xCD);
    CHECK(f.event == TouchEvent::Contact);
    const uint8_t hi[6] = {kGestureLongPress, 0x01, 0x0B, 0x12, 0x01, 0x34};
    f = parse_cst816s(hi);
    CHECK(f.x == 0xB12 && f.y == 0x134 && f.gesture == kGestureLongPress);
    const uint8_t none[6] = {0, 0, 0x40, 0, 0, 0};
    CHECK(!parse_cst816s(none).down);
}

TEST("long press needs an unbroken hold") {
    LongPressTracker t(1000);
    CHECK(!t.update(true, 0));
    CHECK(!t.update(true, 900));
    CHECK(t.update(true, 1000));
    CHECK(!t.update(false, 1100));
    CHECK(!t.update(true, 1200));
    CHECK(!t.update(true, 2100));
    CHECK(t.update(true, 2200));
}

TEST("long press survives a timer wrap") {
    LongPressTracker t(1000);
    CHECK(!t.update(true, 0xFFFFFF00u));
    CHECK(t.update(true, 0x000000FFu + 0x400));
}
