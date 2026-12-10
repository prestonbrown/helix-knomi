// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "check.h"
#include "eyes_draw.h"

using namespace knomi;
using namespace knomi::eyes;

namespace {

constexpr int kSize = 240;

struct Canvas {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(kSize * kSize * 2, 0);
    px::Target target() {
        px::Target t;
        t.buf = bytes.data();
        t.stride = kSize * 2;
        t.area = {0, 0, kSize - 1, kSize - 1};
        t.clip = t.area;
        return t;
    }
    bool touched(int x, int y) const { return bytes[(y * kSize + x) * 2] || bytes[(y * kSize + x) * 2 + 1]; }
    uint16_t at(int x, int y) { return target().get(x, y); }
};

const Colors kColors = colors_for(Palette{});

Frame frame_at(Mood m, Look look, float seconds, uint32_t seed = 7) {
    Animator a(seed);
    Frame f;
    for (float t = 0; t <= seconds; t += 1.0f / 30.0f) f = a.step(m, t, 1.0f / 30.0f, look, true);
    return f;
}

int ix(float v) { return static_cast<int>(std::floor(v)); }

}  // namespace

bool in_any(const px::Rect* r, int n, int x, int y) {
    for (int i = 0; i < n; i++)
        if (x >= r[i].x1 && x <= r[i].x2 && y >= r[i].y1 && y <= r[i].y2) return true;
    return false;
}

TEST("eyes draw: nothing lands outside the frame's regions") {
    for (int look = 0; look < kLookCount; look++) {
        for (int m = 0; m < kMoodCount; m++) {
            for (float t : {0.4f, 1.3f, 2.9f, 4.6f}) {
                const Frame f = frame_at(static_cast<Mood>(m), static_cast<Look>(look), t);
                Canvas c;
                px::Target tg = c.target();
                draw(tg, f, kColors);
                px::Rect r[kRegionCount];
                regions(f, r);
                int outside = 0, inside = 0;
                for (int y = 0; y < kSize; y++)
                    for (int x = 0; x < kSize; x++) {
                        if (!c.touched(x, y)) continue;
                        (in_any(r, kRegionCount, x, y) ? inside : outside)++;
                    }
                CHECK(outside == 0);
                if (!(static_cast<Mood>(m) == Mood::Peek && t < 0.5f)) CHECK(inside > 200);
            }
        }
    }
}

// The largest difference in any 565 channel, scaled to 0..255.
int max_channel_diff(uint16_t a, uint16_t b) {
    const uint32_t x = px::from565(a), y = px::from565(b);
    int d = 0;
    for (int s = 0; s < 24; s += 8) d = std::max(d, std::abs(static_cast<int>((x >> s) & 0xFF) - static_cast<int>((y >> s) & 0xFF)));
    return d;
}

TEST("eyes draw: a screen redrawn only where changed keeps matching the frame") {
    // What the saver does: advance the frame on screen and redraw only the rects it names.
    for (int look = 0; look < kLookCount; look++) {
        for (int m = 0; m < kMoodCount; m++) {
            Animator a(13);
            Frame shown = a.step(static_cast<Mood>(m), 0, 1.0f / 30.0f, static_cast<Look>(look), true);
            Canvas screen;
            px::Target ts = screen.target();
            draw(ts, shown, kColors);
            int worst = 0;
            for (float t = 1.0f / 30.0f; t < 4.0f; t += 1.0f / 30.0f) {
                const Frame next = a.step(static_cast<Mood>(m), t, 1.0f / 30.0f, static_cast<Look>(look), true);
                px::Rect dirty[2 * kRegionCount];
                const int n = advance(shown, next, dirty);
                if (n == 0) continue;
                for (int k = 0; k < n; k++) {
                    px::Target part = screen.target();
                    part.clip = dirty[k];
                    for (int y = dirty[k].y1; y <= dirty[k].y2; y++) part.span(y, dirty[k].x1, dirty[k].x2, 0, 255);
                    draw(part, shown, kColors);
                }
                Canvas fresh;
                px::Target tf = fresh.target();
                draw(tf, shown, kColors);
                for (int y = 0; y < kSize; y++)
                    for (int x = 0; x < kSize; x++) worst = std::max(worst, max_channel_diff(screen.at(x, y), fresh.at(x, y)));
            }
            CHECK(worst == 0);
        }
    }
}

TEST("eyes draw: the nozzle look has a dark pupil in an eye-colored eye") {
    const Frame f = frame_at(Mood::Neutral, Look::Nozzle, 0.5f);
    Canvas c;
    px::Target t = c.target();
    draw(t, f, kColors);
    const Eye& e = f.eye[0];
    CHECK(c.at(ix(e.px), ix(e.py)) == px::to565(kColors.pupil));
    // The bottom of the eye, away from the pupil.
    const int by = ix(e.cy + e.h / 2 - 5);
    const int bx = ix(e.px > e.cx ? e.cx - e.w / 4 : e.cx + e.w / 4);
    CHECK(c.at(bx, by) == px::to565(kColors.eye));
    CHECK(!c.touched(ix(e.cx), ix(e.cy - e.h / 2 - 6)));  // between the eye and its brow
}

TEST("eyes draw: the classic look has whites, an iris and a pupil") {
    const Frame f = frame_at(Mood::Neutral, Look::Classic, 0.5f);
    Canvas c;
    px::Target t = c.target();
    draw(t, f, kColors);
    const Eye& e = f.eye[1];
    CHECK(c.at(ix(e.px), ix(e.py)) == px::to565(kColors.pupil));
    CHECK(c.at(ix(e.px + e.pr * 0.75f), ix(e.py)) == px::to565(kColors.eye));
    const int by = ix(e.cy + e.h / 2 - 4);
    CHECK(c.at(ix(e.cx), by) == px::to565(kColors.sclera) || std::fabs(e.py - (e.cy + e.h / 2)) < e.pr + 5);
}

TEST("eyes draw: side-eye's lids hide the top of the eye") {
    const Frame f = frame_at(Mood::SideEye, Look::Nozzle, 1.5f);
    Canvas c;
    px::Target t = c.target();
    draw(t, f, kColors);
    for (const Eye& e : f.eye) {
        CHECK(!c.touched(ix(e.cx), ix(e.cy - e.h / 2 + 4)));
        CHECK(c.touched(ix(e.cx), ix(e.low - 4)));
    }
}

TEST("eyes draw: closed eyes draw their curve, not the eye") {
    const Frame f = frame_at(Mood::Asleep, Look::Nozzle, 0.5f);
    Canvas c;
    px::Target t = c.target();
    draw(t, f, kColors);
    for (const Eye& e : f.eye) {
        CHECK(!c.touched(ix(e.cx), ix(e.cy - e.h / 4)));
        const float mid = (e.line_y0 + e.line_yc) / 2;  // the curve's middle point
        CHECK(c.at(ix(e.cx), ix(mid)) == px::to565(kColors.eye));
    }
}

TEST("eyes draw: the pixel look draws whole blocks on an 8 px grid") {
    for (const Mood m : {Mood::Neutral, Mood::SideEye, Mood::Hearts, Mood::Startled, Mood::Cooling}) {
        Frame f = frame_at(m, Look::Pixel, 1.2f);
        f.sweat = Drop{};
        Canvas c;
        px::Target t = c.target();
        draw(t, f, kColors);
        int gaps = 0, blocks = 0;
        for (int y = 0; y < kSize; y++)
            for (int x = 0; x < kSize; x++) {
                if (!c.touched(x, y)) continue;
                if (x % 8 == 7 || y % 8 == 7) gaps++;
                else blocks++;
            }
        CHECK(gaps == 0);
        CHECK(blocks > 500);
    }
}

TEST("eyes draw: heart pupils are heart-colored") {
    const Frame f = frame_at(Mood::Hearts, Look::Nozzle, 0.5f);
    Canvas c;
    px::Target t = c.target();
    draw(t, f, kColors);
    CHECK(c.at(ix(f.eye[0].px), ix(f.eye[0].py)) == px::to565(kColors.heart));
}

TEST("eyes draw: a held gaze redraws nothing; blinks and darts do") {
    Animator a(7);
    Frame prev = a.step(Mood::Neutral, 0, 1.0f / 30.0f, Look::Nozzle, true);
    int still = 0, moving = 0;
    for (float t = 0; t < 8.0f; t += 1.0f / 30.0f) {
        const Frame f = a.step(Mood::Neutral, t, 1.0f / 30.0f, Look::Nozzle, true);
        px::Rect dirty[2 * kRegionCount];
        (advance(prev, f, dirty) == 0 ? still : moving)++;
    }
    CHECK(still > 120);
    CHECK(moving > 10);
}

TEST("eyes draw: a drop sliding by the eye redraws the drop, not the eye") {
    Frame a = frame_at(Mood::Cooling, Look::Nozzle, 1.0f);
    Frame b = a;
    b.sweat.y += 1.0f;
    px::Rect dirty[2 * kRegionCount];
    const int n = advance(a, b, dirty);
    CHECK(n == 2);
    for (int i = 0; i < n; i++) CHECK(dirty[i].x2 - dirty[i].x1 < 20);
}

TEST("eyes draw: the layers look stacks the eye from lines with gaps between") {
    const Frame f = frame_at(Mood::Neutral, Look::Layers, 0.5f);
    Canvas c;
    px::Target t = c.target();
    draw(t, f, kColors);
    const Eye& e = f.eye[0];
    const int x = ix(e.px > e.cx ? e.cx - e.w / 3 : e.cx + e.w / 3);  // the side away from the pupil
    int lines = 0, gaps = 0;
    for (int y = ix(e.cy - e.h / 2 + 4); y < ix(e.cy + e.h / 2 - 4); y++) (c.touched(x, y) ? lines : gaps)++;
    CHECK(gaps >= 10);
    CHECK(lines >= 2 * gaps);
}
