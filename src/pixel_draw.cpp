// SPDX-License-Identifier: GPL-3.0-or-later
#include "pixel_draw.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <vector>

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

inline int clamp_to_int(float v) { return static_cast<int>(v < -1e6f ? -1e6f : (v > 1e6f ? 1e6f : v)); }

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
    // put() over row[x0..x1] at one alpha.
    void run(Pixel* row, int x0, int x1, int alpha) const {
        if (alpha >= 255) {
            for (int x = x0; x <= x1; x++) row[x] = stored;
        } else if (alpha > 0) {
            const uint32_t mix = static_cast<uint32_t>(alpha + 4) >> 3;
            for (int x = x0; x <= x1; x++) {
                const uint32_t bg = spread(swapped ? bswap(row[x]) : row[x]);
                const uint32_t res = ((((fg_wide - bg) * mix) >> 5) + bg) & 0x07E0F81Fu;
                const uint16_t v = static_cast<uint16_t>((res >> 16) | res);
                row[x] = swapped ? bswap(v) : v;
            }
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

namespace {

inline int ifloor(float v) {
    const int i = static_cast<int>(v);
    return i - (v < static_cast<float>(i) ? 1 : 0);
}
inline int iceil(float v) {
    const int i = static_cast<int>(v);
    return i + (v > static_cast<float>(i) ? 1 : 0);
}

// The radial shape of a full ring, row by row: fully covered runs and the anti-aliased
// pixels between them with their coverage. Rings repeat every frame with the same
// geometry, so this is built once per geometry and only the angle tests run per frame.
struct RingTable {
    struct Segment {
        int16_t x0, x1;    // inclusive
        int16_t cov_off;   // index of x0's coverage in `cov`; -1 for a solid run
    };
    float cx = 0, cy = 0, r = 0, half_w = 0;
    int y0 = 0;  // first row
    std::vector<uint16_t> row_first;  // per row: first segment; one extra entry at the end
    std::vector<Segment> segs;
    std::vector<uint8_t> cov;

    bool matches(const Arc& a) const { return cx == a.cx && cy == a.cy && r == a.r && half_w == a.half_w; }

    void build(const Arc& a) {
        cx = a.cx;
        cy = a.cy;
        r = a.r;
        half_w = a.half_w;
        row_first.clear();
        segs.clear();
        cov.clear();
        const float hw = a.half_w;
        const float ro = a.r + hw, ri = std::max(0.0f, a.r - hw);
        const float ro_aa2 = (ro + 0.5f) * (ro + 0.5f);
        // Pixels whose centers fall in [ri + 0.5, ro - 0.5] are fully inside the band.
        const float solid_in2 = (ri + 0.5f) * (ri + 0.5f), solid_out2 = (ro - 0.5f) * (ro - 0.5f);
        y0 = ifloor(a.cy - ro - 1.0f);
        const int y1 = iceil(a.cy + ro + 1.0f);
        for (int y = y0; y <= y1; y++) {
            row_first.push_back(static_cast<uint16_t>(segs.size()));
            const float py = y + 0.5f - a.cy, py2 = py * py;
            if (py2 > ro_aa2) continue;
            const float xo = fsqrt(ro_aa2 - py2);
            const int xa = ifloor(a.cx - xo), xb = ifloor(a.cx + xo);
            bool in_solid = false, open = false;
            for (int x = xa; x <= xb; x++) {
                const float px = x + 0.5f - a.cx, d2 = px * px + py2;
                float c;
                bool solid = false;
                if (d2 >= solid_in2 && d2 <= solid_out2) {
                    solid = true;
                    c = 1.0f;
                } else {
                    c = clamp01(hw + 0.5f - std::fabs(fsqrt(d2) - a.r));
                }
                const int alpha = static_cast<int>(c * 255.0f + 0.5f);
                if (alpha <= 0) {
                    open = false;
                    continue;
                }
                if (open && solid == in_solid && segs.back().x1 == x - 1) {
                    segs.back().x1 = static_cast<int16_t>(x);
                } else {
                    segs.push_back({static_cast<int16_t>(x), static_cast<int16_t>(x),
                                    static_cast<int16_t>(solid ? -1 : static_cast<int>(cov.size()))});
                    open = true;
                    in_solid = solid;
                }
                if (!solid) cov.push_back(static_cast<uint8_t>(alpha));
            }
        }
        row_first.push_back(static_cast<uint16_t>(segs.size()));
    }
};

// Rings recently drawn; a face uses only a few geometries.
RingTable& ring_table(const Arc& a) {
    static RingTable tables[4];
    static int next = 0;
    for (RingTable& t : tables)
        if (!t.row_first.empty() && t.matches(a)) return t;
    RingTable& t = tables[next];
    next = (next + 1) % 4;
    t.build(a);
    return t;
}

}  // namespace

void arc(Target& t, const Arc& a, uint32_t rgb, int opa) {
    if (opa <= 0 || a.end_deg <= a.start_deg) return;
    Rect box = arc_bounds(a);
    if (!intersect(box, t.clip)) return;
    const RingTable& table = ring_table(a);

    const float hw = a.half_w;
    const float span_deg = a.end_deg - a.start_deg;
    const bool full = span_deg >= 360.0f;
    const bool wide = span_deg > 180.0f;
    float ux = 0, uy = 0, vx = 0, vy = 0;
    if (!full) {
        dir(a.start_deg, &ux, &uy);
        dir(a.end_deg, &vx, &vy);
    }
    const float e0x = ux * a.r, e0y = uy * a.r, e1x = vx * a.r, e1y = vy * a.r;
    const float cap_out2 = (hw + 0.5f) * (hw + 0.5f);
    const float cap_in2 = hw > 0.5f ? (hw - 0.5f) * (hw - 0.5f) : 0.0f;
    const float reach = hw + 1.0f;

    const Ink ink(t, rgb);
    const int rows = static_cast<int>(table.row_first.size()) - 1;
    for (int y = box.y1; y <= box.y2; y++) {
        const int ri = y - table.y0;
        if (ri < 0 || ri >= rows) continue;
        const int s0 = table.row_first[ri], s1 = table.row_first[ri + 1];
        if (s0 == s1) continue;
        const float py = y + 0.5f - a.cy;

        // The columns inside the angle span, from cross(start, p) >= 0 and
        // cross(p, end) >= 0: both for a span up to 180 degrees, either for a wider one.
        XRange in_a, out_a;  // narrow: inside is in_a; wide: inside is everything but out_a
        XRange cap0{1, 0}, cap1{1, 0};  // columns a round cap can reach on this row
        if (!full) {
            const XRange u = half_line(uy, ux * py, true, a.cx);
            const XRange v = half_line(vy, py * vx, false, a.cx);
            if (!wide) {
                in_a = {std::max(u.lo, v.lo), std::min(u.hi, v.hi)};
            } else {
                const XRange nu = complement(u), nv = complement(v);
                out_a = {std::max(nu.lo, nv.lo), std::min(nu.hi, nv.hi)};
            }
            if (std::fabs(py - e0y) <= reach) cap0 = {ifloor(a.cx + e0x - reach), iceil(a.cx + e0x + reach)};
            if (std::fabs(py - e1y) <= reach) cap1 = {ifloor(a.cx + e1x - reach), iceil(a.cx + e1x + reach)};
        }

        Pixel* row = row_of(t, y);
        // Paints [x0, x1] of segment sg, all of it inside the angle span.
        auto paint = [&](const RingTable::Segment& sg, int x0, int x1) {
            if (x0 > x1) return;
            if (sg.cov_off < 0) {
                ink.run(row, x0, x1, opa);
                return;
            }
            const uint8_t* c = &table.cov[sg.cov_off - sg.x0];
            for (int x = x0; x <= x1; x++) ink.put(row + x, div255(c[x] * opa));
        };
        // Pixels of [x0, x1] outside the span that a round cap reaches.
        auto caps = [&](int x0, int x1) {
            const XRange* both[2] = {&cap0, &cap1};
            for (int k = 0; k < 2; k++) {
                const int c0 = std::max(x0, both[k]->lo), c1 = std::min(x1, both[k]->hi);
                for (int x = c0; x <= c1; x++) {
                    // The second cap's columns may overlap the first's; skip those.
                    if (k == 1 && x >= cap0.lo && x <= cap0.hi) continue;
                    const float px = x + 0.5f - a.cx;
                    const float d0 = (px - e0x) * (px - e0x) + (py - e0y) * (py - e0y);
                    const float d1 = (px - e1x) * (px - e1x) + (py - e1y) * (py - e1y);
                    const float dc = std::min(d0, d1);
                    if (dc >= cap_out2) continue;
                    const float cov = dc <= cap_in2 ? 1.0f : clamp01(hw + 0.5f - fsqrt(dc));
                    ink.put(row + x, static_cast<int>(cov * opa + 0.5f));
                }
            }
        };
        for (int si = s0; si < s1; si++) {
            const RingTable::Segment& sg = table.segs[si];
            const int x0 = std::max<int>(sg.x0, box.x1), x1 = std::min<int>(sg.x1, box.x2);
            if (x0 > x1) continue;
            if (full) {
                paint(sg, x0, x1);
            } else if (!wide) {
                const int i0 = std::max(x0, in_a.lo), i1 = std::min(x1, in_a.hi);
                paint(sg, i0, i1);
                if (i0 > i1) {
                    caps(x0, x1);
                } else {
                    caps(x0, i0 - 1);
                    caps(i1 + 1, x1);
                }
            } else {
                const int o0 = std::max(x0, out_a.lo), o1 = std::min(x1, out_a.hi);
                if (o0 > o1) {
                    paint(sg, x0, x1);
                } else {
                    paint(sg, x0, o0 - 1);
                    paint(sg, o1 + 1, x1);
                    caps(o0, o1);
                }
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
    // Each channel steps linearly from top to bottom in 16.16 fixed point.
    const uint16_t c0 = to565(top), c1 = to565(bottom);
    const int h = y_bottom - y_top;
    const int32_t r0 = (c0 >> 11) << 16, g0 = ((c0 >> 5) & 0x3F) << 16, b0 = (c0 & 0x1F) << 16;
    const int32_t dr = h > 0 ? (((c1 >> 11) << 16) - r0) / h : 0;
    const int32_t dg = h > 0 ? ((((c1 >> 5) & 0x3F) << 16) - g0) / h : 0;
    const int32_t db = h > 0 ? (((c1 & 0x1F) << 16) - b0) / h : 0;
    const int k = box.y1 - y_top;
    int32_t r = r0 + dr * k + 0x8000, g = g0 + dg * k + 0x8000, b = b0 + db * k + 0x8000;
    for (int y = box.y1; y <= box.y2; y++, r += dr, g += dg, b += db) {
        uint16_t c = static_cast<uint16_t>(((r >> 16) << 11) | ((g >> 16) << 5) | (b >> 16));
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

int chord_width(float r, float y0, float y1, float margin) {
    const float y = std::max(std::fabs(y0), std::fabs(y1));
    if (y >= r) return 0;
    const float w = 2.0f * std::sqrt(r * r - y * y) - 2.0f * margin;
    return w > 0.0f ? static_cast<int>(w) : 0;
}

}  // namespace knomi::px
