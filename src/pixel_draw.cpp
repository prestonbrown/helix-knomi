// SPDX-License-Identifier: GPL-3.0-or-later
#include "pixel_draw.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>

namespace knomi::px {

namespace {

constexpr float kDegToRad = 3.14159265f / 180.0f;

// Draw buffers are 16-bit aligned RGB565; this type may alias their bytes.
typedef uint16_t __attribute__((may_alias)) Pixel;

inline uint16_t bswap(uint16_t v) { return static_cast<uint16_t>((v >> 8) | (v << 8)); }

// v / 255, rounded, for v in [0, 255 * 255], without a divide.
inline int div255(int v) {
    v += 128;
    return (v + (v >> 8)) >> 8;
}

// 565 mix with 8-bit alpha: a=255 gives `fg`, a=0 gives `bg`.
inline uint16_t mix565(uint16_t fg, uint16_t bg, int a) {
    const int ia = 255 - a;
    const int r = div255((fg >> 11) * a + (bg >> 11) * ia);
    const int g = div255(((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * ia);
    const int b = div255((fg & 0x1F) * a + (bg & 0x1F) * ia);
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

// sqrtf without the library call (the ESP32-S3 has no square-root instruction and newlib's
// is slow): an inverse-square-root estimate refined twice, relative error about 1e-5.
inline float fsqrt(float x) {
    if (x <= 0.0f) return 0.0f;
    uint32_t i;
    std::memcpy(&i, &x, sizeof i);
    i = 0x5F3759DFu - (i >> 1);
    float y;
    std::memcpy(&y, &i, sizeof y);
    const float h = 0.5f * x;
    y = y * (1.5f - h * y * y);
    y = y * (1.5f - h * y * y);
    return x * y;
}

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

inline bool intersect(Rect& r, const Rect& clip) {
    r.x1 = std::max(r.x1, clip.x1);
    r.y1 = std::max(r.y1, clip.y1);
    r.x2 = std::min(r.x2, clip.x2);
    r.y2 = std::min(r.y2, clip.y2);
    return r.x1 <= r.x2 && r.y1 <= r.y2;
}

// Direction of an angle in degrees clockwise from 12 o'clock, in screen coordinates.
inline void dir(float deg, float* x, float* y) {
    *x = std::sin(deg * kDegToRad);
    *y = -std::cos(deg * kDegToRad);
}

// An integer x range [lo, hi]; INT_MIN / INT_MAX ends are open.
struct XRange {
    int lo = INT_MIN, hi = INT_MAX;
    bool empty() const { return lo > hi; }
};

inline int clamp_to_int(float v) { return static_cast<int>(std::fmax(-1e6f, std::fmin(1e6f, v))); }

// The pixels of a row whose center offset px from the circle's center (at screen x cx)
// satisfies k * px <= c (`at_most`) or k * px >= c.
inline XRange half_line(float k, float c, bool at_most, float cx) {
    XRange r;
    if (std::fabs(k) < 1e-6f) {
        const bool all = at_most ? c >= 0.0f : c <= 0.0f;
        if (!all) r = {1, 0};
        return r;
    }
    const float edge = c / k + cx - 0.5f;  // px == c / k at this x
    const bool below = (k > 0.0f) == at_most;
    if (below) r.hi = clamp_to_int(std::floor(edge));
    else r.lo = clamp_to_int(std::ceil(edge));
    return r;
}

// The complement of a half_line() result, which is all, nothing, or open at one end.
inline XRange complement(const XRange& r) {
    if (r.empty()) return {};
    if (r.lo == INT_MIN && r.hi == INT_MAX) return {1, 0};
    if (r.lo == INT_MIN) return {r.hi + 1, INT_MAX};
    return {INT_MIN, r.lo - 1};
}

// One color painted into a target: stores pixels in the buffer's own byte order and
// blends the way LVGL's lv_color_16_16_mix does (5-bit alpha, all channels at once).
struct Ink {
    uint16_t fg;      // RGB565
    uint16_t stored;  // fg in buffer order
    uint32_t fg_wide;  // fg spread as 0x0GG0RRBB-style fields for the parallel mix
    bool swapped;
    Ink(const Target& t, uint32_t rgb)
        : fg(to565(rgb)), stored(t.swapped ? bswap(fg) : fg), fg_wide(spread(fg)), swapped(t.swapped) {}
    static uint32_t spread(uint16_t c) { return (c | (static_cast<uint32_t>(c) << 16)) & 0x07E0F81Fu; }
    void put(Pixel* p, int alpha) const {
        if (alpha >= 255) {
            *p = stored;
        } else if (alpha > 0) {
            const uint32_t bg = spread(swapped ? bswap(*p) : *p);
            const uint32_t mix = static_cast<uint32_t>(alpha + 4) >> 3;
            const uint32_t res = ((((fg_wide - bg) * mix) >> 5) + bg) & 0x07E0F81Fu;
            const uint16_t v = static_cast<uint16_t>((res >> 16) | res);
            *p = swapped ? bswap(v) : v;
        }
    }
};

// Row y as an array indexed by screen x.
inline Pixel* row_of(const Target& t, int y) {
    return reinterpret_cast<Pixel*>(t.buf + (y - t.area.y1) * t.stride) - t.area.x1;
}

}  // namespace

uint16_t to565(uint32_t rgb) {
    return static_cast<uint16_t>(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}

uint32_t from565(uint16_t c) {
    const uint32_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
    return ((r * 255 / 31) << 16) | ((g * 255 / 63) << 8) | (b * 255 / 31);
}

uint16_t Target::get(int x, int y) const {
    const uint16_t v = row_of(*this, y)[x];
    return swapped ? bswap(v) : v;
}

void Target::blend(int x, int y, uint32_t rgb, int alpha) {
    if (alpha <= 0 || x < clip.x1 || x > clip.x2 || y < clip.y1 || y > clip.y2) return;
    Ink(*this, rgb).put(row_of(*this, y) + x, alpha);
}

void Target::span(int y, int x1, int x2, uint32_t rgb, int alpha) {
    if (alpha <= 0 || y < clip.y1 || y > clip.y2) return;
    x1 = std::max(x1, clip.x1);
    x2 = std::min(x2, clip.x2);
    const Ink ink(*this, rgb);
    Pixel* row = row_of(*this, y);
    for (int x = x1; x <= x2; x++) ink.put(row + x, alpha);
}

Rect arc_bounds(const Arc& a) {
    const float pad = a.half_w + 1.0f;
    float x1, y1, x2, y2;
    if (a.end_deg - a.start_deg >= 360.0f) {
        x1 = a.cx - a.r;
        y1 = a.cy - a.r;
        x2 = a.cx + a.r;
        y2 = a.cy + a.r;
    } else {
        // The centerline's extremes: its two ends, plus every compass point it passes.
        float sx, sy, ex, ey;
        dir(a.start_deg, &sx, &sy);
        dir(a.end_deg, &ex, &ey);
        x1 = std::min(sx, ex);
        x2 = std::max(sx, ex);
        y1 = std::min(sy, ey);
        y2 = std::max(sy, ey);
        const float first = std::ceil(a.start_deg / 90.0f) * 90.0f;
        for (float d = first; d <= a.end_deg; d += 90.0f) {
            const int q = static_cast<int>(std::lround(d / 90.0f)) & 3;  // 0 top, 1 right, 2 bottom, 3 left
            if (q == 0) y1 = -1.0f;
            if (q == 1) x2 = 1.0f;
            if (q == 2) y2 = 1.0f;
            if (q == 3) x1 = -1.0f;
        }
        x1 = a.cx + x1 * a.r;
        x2 = a.cx + x2 * a.r;
        y1 = a.cy + y1 * a.r;
        y2 = a.cy + y2 * a.r;
    }
    return {static_cast<int>(std::floor(x1 - pad)), static_cast<int>(std::floor(y1 - pad)),
            static_cast<int>(std::ceil(x2 + pad)), static_cast<int>(std::ceil(y2 + pad))};
}

void arc(Target& t, const Arc& a, uint32_t rgb, int opa) {
    if (opa <= 0 || a.end_deg <= a.start_deg) return;
    Rect box = arc_bounds(a);
    if (!intersect(box, t.clip)) return;

    const float hw = a.half_w;
    const float ro = a.r + hw, ri = std::max(0.0f, a.r - hw);
    const float ro_aa2 = (ro + 0.5f) * (ro + 0.5f);
    const float ri_aa = std::max(0.0f, ri - 0.5f), ri_aa2 = ri_aa * ri_aa;
    // Pixels whose centers fall in [ri + 0.5, ro - 0.5] are fully inside the band.
    const float solid_in2 = (ri + 0.5f) * (ri + 0.5f), solid_out2 = (ro - 0.5f) * (ro - 0.5f);

    const float span_deg = a.end_deg - a.start_deg;
    const bool full = span_deg >= 360.0f;
    const bool wide = span_deg > 180.0f;
    float ux, uy, vx, vy;
    dir(a.start_deg, &ux, &uy);
    dir(a.end_deg, &vx, &vy);
    const float e0x = ux * a.r, e0y = uy * a.r, e1x = vx * a.r, e1y = vy * a.r;
    const float cap_out2 = (hw + 0.5f) * (hw + 0.5f);
    const float cap_in2 = hw > 0.5f ? (hw - 0.5f) * (hw - 0.5f) : 0.0f;

    const Ink ink(t, rgb);
    for (int y = box.y1; y <= box.y2; y++) {
        const float py = y + 0.5f - a.cy, py2 = py * py;
        if (py2 > ro_aa2) continue;
        const float xo = fsqrt(ro_aa2 - py2);
        const int xa = std::max(box.x1, static_cast<int>(std::floor(a.cx - xo)));
        const int xb = std::min(box.x2, static_cast<int>(std::floor(a.cx + xo)));
        // The hole: pixels whose centers sit inside the inner anti-aliased edge.
        int hole_a = INT_MAX, hole_b = INT_MIN;
        if (py2 < ri_aa2) {
            const float xi = fsqrt(ri_aa2 - py2);
            hole_a = static_cast<int>(std::ceil(a.cx - xi - 0.5f));
            hole_b = static_cast<int>(std::floor(a.cx + xi - 0.5f));
        }
        // Fully covered runs left and right of the hole.
        int sl1 = INT_MAX, sr1 = INT_MIN, sl2 = INT_MAX, sr2 = INT_MIN;
        if (py2 <= solid_out2) {
            const float so = fsqrt(solid_out2 - py2);
            const float si = py2 < solid_in2 ? fsqrt(solid_in2 - py2) : 0.0f;
            sl1 = static_cast<int>(std::ceil(a.cx - so - 0.5f));
            sr1 = static_cast<int>(std::floor(a.cx - si - 0.5f));
            sl2 = static_cast<int>(std::ceil(a.cx + si - 0.5f));
            sr2 = static_cast<int>(std::floor(a.cx + so - 0.5f));
        }

        // The pixels inside the angle span, from cross(start, p) >= 0 and cross(p, end) >= 0:
        // both for a span up to 180 degrees, either for a wider one.
        XRange in_a, out_a;  // narrow: inside is in_a; wide: inside is everything but out_a
        bool angle_all = full;
        if (!full) {
            const XRange u = half_line(uy, ux * py, true, a.cx);   // ux*py - uy*px >= 0
            const XRange v = half_line(vy, py * vx, false, a.cx);  // px*vy - py*vx >= 0
            if (!wide) {
                in_a = {std::max(u.lo, v.lo), std::min(u.hi, v.hi)};
            } else {
                // Outside the span: both tests fail.
                const XRange nu = complement(u), nv = complement(v);
                out_a = {std::max(nu.lo, nv.lo), std::min(nu.hi, nv.hi)};
            }
        }
        // Columns where a round cap can reach on this row.
        XRange cap0{1, 0}, cap1{1, 0};
        if (!full) {
            const float reach = hw + 1.0f;
            if (std::fabs(py - e0y) <= reach) cap0 = {clamp_to_int(std::floor(a.cx + e0x - reach)), clamp_to_int(std::ceil(a.cx + e0x + reach))};
            if (std::fabs(py - e1y) <= reach) cap1 = {clamp_to_int(std::floor(a.cx + e1x - reach)), clamp_to_int(std::ceil(a.cx + e1x + reach))};
        }

        Pixel* row = row_of(t, y);
        // Two runs, left and right of the hole (one when the row misses the hole).
        const int runs[2][2] = {{xa, std::min(xb, hole_a == INT_MAX ? xb : hole_a - 1)},
                                {std::max(xa, hole_b + 1), hole_a == INT_MAX ? xa - 1 : xb}};
        for (const auto& run : runs) {
            for (int x = run[0]; x <= run[1]; x++) {
                const bool in_angle = angle_all || (wide ? (x < out_a.lo || x > out_a.hi) : (x >= in_a.lo && x <= in_a.hi));
                const bool solid = (x >= sl1 && x <= sr1) || (x >= sl2 && x <= sr2);
                if (in_angle && solid) {
                    ink.put(row + x, opa);
                    continue;
                }
                const float px = x + 0.5f - a.cx;
                float cov;
                if (in_angle) {
                    cov = clamp01(hw + 0.5f - std::fabs(fsqrt(px * px + py2) - a.r));
                } else {
                    // Outside the span only the round caps can reach.
                    if (!(x >= cap0.lo && x <= cap0.hi) && !(x >= cap1.lo && x <= cap1.hi)) continue;
                    const float d0 = (px - e0x) * (px - e0x) + (py - e0y) * (py - e0y);
                    const float d1 = (px - e1x) * (px - e1x) + (py - e1y) * (py - e1y);
                    const float dc = std::min(d0, d1);
                    if (dc >= cap_out2) continue;
                    cov = dc <= cap_in2 ? 1.0f : clamp01(hw + 0.5f - fsqrt(dc));
                }
                ink.put(row + x, static_cast<int>(cov * opa + 0.5f));
            }
        }
    }
}

// Coverage falls from 1 at r_full to 0 at r_none, smoothstep-shaped when kSmooth, else linear.
template <bool kSmooth>
void radial(Target& t, float cx, float cy, float r_full, float r_none, uint32_t rgb, int opa) {
    if (opa <= 0 || r_none <= 0.0f) return;
    Rect box{static_cast<int>(std::floor(cx - r_none)), static_cast<int>(std::floor(cy - r_none)),
             static_cast<int>(std::ceil(cx + r_none)), static_cast<int>(std::ceil(cy + r_none))};
    if (!intersect(box, t.clip)) return;
    const float full2 = r_full > 0.0f ? r_full * r_full : 0.0f, none2 = r_none * r_none;
    const float inv = 1.0f / (r_none - r_full);
    const Ink ink(t, rgb);
    for (int y = box.y1; y <= box.y2; y++) {
        const float py = y + 0.5f - cy;
        Pixel* row = row_of(t, y);
        for (int x = box.x1; x <= box.x2; x++) {
            const float px = x + 0.5f - cx, d2 = px * px + py * py;
            if (d2 >= none2) continue;
            float cov = 1.0f;
            if (d2 > full2) {
                cov = (r_none - fsqrt(d2)) * inv;
                if (kSmooth) cov = cov * cov * (3.0f - 2.0f * cov);
            }
            ink.put(row + x, static_cast<int>(cov * opa + 0.5f));
        }
    }
}

void disc(Target& t, float cx, float cy, float r, uint32_t rgb, int opa) {
    radial<false>(t, cx, cy, r - 0.5f, r + 0.5f, rgb, opa);
}

void glow(Target& t, float cx, float cy, float r_full, float r_none, uint32_t rgb, int opa) {
    radial<true>(t, cx, cy, r_full, r_none, rgb, opa);
}

void column(Target& t, int x1, int x2, int y_top, int y_bottom, uint32_t top, uint32_t bottom) {
    Rect box{x1, y_top, x2, y_bottom};
    if (!intersect(box, t.clip)) return;
    const uint16_t c0 = to565(top), c1 = to565(bottom);
    const int h = y_bottom - y_top;
    for (int y = box.y1; y <= box.y2; y++) {
        const int mix = h > 0 ? (y - y_top) * 255 / h : 0;
        uint16_t c = mix565(c1, c0, mix);
        if (t.swapped) c = bswap(c);
        Pixel* row = row_of(t, y);
        for (int x = box.x1; x <= box.x2; x++) row[x] = c;
    }
}

void line(Target& t, float x0, float y0, float x1, float y1, float width, uint32_t rgb, int opa) {
    if (opa <= 0) return;
    const float hw = width * 0.5f, pad = hw + 1.0f;
    Rect box{static_cast<int>(std::floor(std::min(x0, x1) - pad)), static_cast<int>(std::floor(std::min(y0, y1) - pad)),
             static_cast<int>(std::ceil(std::max(x0, x1) + pad)), static_cast<int>(std::ceil(std::max(y0, y1) + pad))};
    if (!intersect(box, t.clip)) return;
    const float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    const float inv_len2 = len2 > 0.0f ? 1.0f / len2 : 0.0f;
    const float reach2 = (hw + 0.5f) * (hw + 0.5f);
    const Ink ink(t, rgb);
    for (int y = box.y1; y <= box.y2; y++) {
        Pixel* row = row_of(t, y);
        for (int x = box.x1; x <= box.x2; x++) {
            const float px = x + 0.5f - x0, py = y + 0.5f - y0;
            const float s = clamp01((px * dx + py * dy) * inv_len2);
            const float ex = px - s * dx, ey = py - s * dy, e2 = ex * ex + ey * ey;
            if (e2 >= reach2) continue;
            ink.put(row + x, static_cast<int>(clamp01(hw + 0.5f - fsqrt(e2)) * opa + 0.5f));
        }
    }
}

}  // namespace knomi::px
