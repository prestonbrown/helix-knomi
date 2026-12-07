// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <vector>

#include "check.h"
#include "pixel_draw.h"

using namespace knomi::px;

namespace {

constexpr int kSize = 240;

struct Frame {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(kSize * kSize * 2, 0);
    Target target(bool swapped = false) {
        Target t;
        t.buf = bytes.data();
        t.stride = kSize * 2;
        t.area = {0, 0, kSize - 1, kSize - 1};
        t.clip = t.area;
        t.swapped = swapped;
        return t;
    }
    bool touched(int x, int y) const { return bytes[(y * kSize + x) * 2] || bytes[(y * kSize + x) * 2 + 1]; }
};

Arc ring(float start, float end) {
    Arc a;
    a.cx = a.cy = 120.0f;
    a.r = 102.0f;
    a.half_w = 9.0f;
    a.start_deg = start;
    a.end_deg = end;
    return a;
}

bool inside(const Rect& r, int x, int y) { return x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2; }

}  // namespace

TEST("a full ring covers its band and leaves the hole and the outside alone") {
    Frame f;
    Target t = f.target();
    arc(t, ring(0.0f, 360.0f), 0xFFFFFF, 255);
    CHECK(t.get(120, 18) == 0xFFFF);   // on the centerline at 12 o'clock
    CHECK(t.get(222, 120) == 0xFFFF);  // and at 3 o'clock
    CHECK(!f.touched(120, 120));
    CHECK(!f.touched(120, 30));        // inside the inner edge (radius 93)
    CHECK(!f.touched(120, 7));         // outside the outer edge (radius 111)
}

TEST("a partial arc covers its span and nothing well outside it") {
    const float spans[][2] = {{0.0f, 10.0f}, {30.0f, 100.0f}, {0.0f, 170.0f}, {0.0f, 200.0f}, {250.0f, 359.0f}, {95.0f, 275.0f}};
    for (const auto& s : spans) {
        Frame f;
        Target t = f.target();
        const Arc a = ring(s[0], s[1]);
        arc(t, a, 0xFFFFFF, 255);
        for (float d = s[0]; d <= s[1]; d += 1.0f) {
            const float rad = d * 3.14159265f / 180.0f;
            const int x = static_cast<int>(120.0f + std::sin(rad) * 102.0f);
            const int y = static_cast<int>(120.0f - std::cos(rad) * 102.0f);
            CHECK(t.get(x, y) == 0xFFFF);
        }
        // 20 degrees past either end is beyond the 9 px round cap.
        for (float d : {s[0] - 20.0f, s[1] + 20.0f}) {
            const float rad = d * 3.14159265f / 180.0f;
            CHECK(!f.touched(static_cast<int>(120.0f + std::sin(rad) * 102.0f),
                             static_cast<int>(120.0f - std::cos(rad) * 102.0f)));
        }
    }
}

TEST("arc bounds hold every point of the band") {
    const float spans[][2] = {{0.0f, 10.0f}, {30.0f, 100.0f}, {0.0f, 170.0f}, {80.0f, 280.0f}, {181.0f, 359.0f}, {0.0f, 360.0f}};
    for (const auto& s : spans) {
        const Arc a = ring(s[0], s[1]);
        const Rect b = arc_bounds(a);
        int outside = 0;
        for (float d = s[0]; d <= s[1]; d += 0.25f) {
            const float rad = d * 3.14159265f / 180.0f;
            for (float r : {a.r - a.half_w, a.r, a.r + a.half_w}) {
                const int x = static_cast<int>(std::floor(a.cx + std::sin(rad) * r));
                const int y = static_cast<int>(std::floor(a.cy - std::cos(rad) * r));
                if (!inside(b, x, y)) outside++;
            }
        }
        CHECK(outside == 0);
    }
}

TEST("drawing respects the clip") {
    Frame f;
    Target t = f.target();
    t.clip = {0, 0, kSize - 1, 119};
    arc(t, ring(0.0f, 360.0f), 0xFFFFFF, 255);
    disc(t, 120.0f, 200.0f, 10.0f, 0xFFFFFF, 255);
    for (int y = 120; y < kSize; y++)
        for (int x = 0; x < kSize; x++) CHECK(!f.touched(x, y));
    CHECK(t.get(120, 18) == 0xFFFF);
}

TEST("swapped targets store big-endian pixels") {
    Frame f;
    Target t = f.target(true);
    t.span(5, 10, 10, 0xFF0000, 255);  // red is 0xF800
    CHECK(f.bytes[(5 * kSize + 10) * 2] == 0xF8);
    CHECK(f.bytes[(5 * kSize + 10) * 2 + 1] == 0x00);
    CHECK(t.get(10, 5) == 0xF800);
}

TEST("blending at half alpha lands halfway") {
    Frame f;
    Target t = f.target();
    t.span(0, 0, 0, 0xFFFFFF, 128);
    const uint32_t c = from565(t.get(0, 0));
    CHECK(((c >> 16) & 0xFF) >= 120 && ((c >> 16) & 0xFF) <= 136);
    t.span(1, 0, 0, 0xFFFFFF, 255);
    CHECK(t.get(0, 1) == 0xFFFF);
}

TEST("chord_width is the circle across the rows furthest from center") {
    CHECK(chord_width(100.0f, 0.0f, 0.0f, 0.0f) == 200);
    CHECK(chord_width(100.0f, -10.0f, 60.0f, 0.0f) == 160);   // the row at 60 is the narrow one
    CHECK(chord_width(100.0f, -60.0f, -40.0f, 5.0f) == 150);  // margin off each side
    CHECK(chord_width(100.0f, 90.0f, 110.0f, 0.0f) == 0);     // rows leaving the circle
    CHECK(chord_width(10.0f, 0.0f, 0.0f, 20.0f) == 0);        // margins wider than the circle
}
