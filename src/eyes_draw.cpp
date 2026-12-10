// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every shape is a signed distance (negative inside) evaluated at pixel centers; coverage
// is 0.5 minus the distance, clamped, which anti-aliases edges by about one pixel. Pupils,
// glints and spirals are cut to the visible eye by taking the smaller coverage.
#include "eyes_draw.h"

#include <algorithm>
#include <cmath>

namespace knomi::eyes {

namespace {

constexpr int kBlock = 8;  // the pixel look's grid
constexpr float kBrowHalf = 3.5f, kLineHalf = 4.0f, kSpiralHalf = 2.25f;
constexpr float kBlushDx = 74.0f, kBlushR = 11.0f;
constexpr float kPi = 3.14159265f;

float dist(float dx, float dy) { return std::sqrt(dx * dx + dy * dy); }
// Outside a box of half-size `h` around (cx, cy), with a pixel to spare.
bool far(float x, float y, float cx, float cy, float h) { return std::fabs(x - cx) > h + 1 || std::fabs(y - cy) > h + 1; }

float cover(float d) { return std::clamp(0.5f - d, 0.0f, 1.0f); }
int alpha(float c) { return static_cast<int>(c * 255.0f + 0.5f); }

float sd_round_box(float x, float y, float hw, float hh, float r) {
    const float qx = std::fabs(x) - hw + r, qy = std::fabs(y) - hh + r;
    const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// A hexagon with points at top and bottom; `r` is the distance from center to a point.
float sd_hex(float x, float y, float r) {
    // iq's flat-sided hexagon, turned a quarter so its points face up and down.
    float px = std::fabs(y), py = std::fabs(x);
    const float kx = -0.866025404f, ky = 0.5f, kz = 0.577350269f;
    const float ri = r * 0.866025404f;  // inradius
    const float d = 2.0f * std::min(kx * px + ky * py, 0.0f);
    px -= d * kx;
    py -= d * ky;
    px -= std::clamp(px, -kz * ri, kz * ri);
    py -= ri;
    return std::sqrt(px * px + py * py) * (py < 0 ? -1.0f : 1.0f);
}

// A heart about `s` tall, centered on the origin, screen y down.
float sd_heart(float x, float y, float s) {
    float px = std::fabs(x) / s, py = 0.55f - y / s;
    float d;
    if (py + px > 1.0f) {
        const float ax = px - 0.25f, ay = py - 0.75f;
        d = std::sqrt(ax * ax + ay * ay) - 0.35355339f;
    } else {
        const float bx = px, by = py - 1.0f;
        const float m = 0.5f * std::max(px + py, 0.0f);
        const float cx = px - m, cy = py - m;
        d = std::sqrt(std::min(bx * bx + by * by, cx * cx + cy * cy)) * (px - py < 0 ? -1.0f : 1.0f);
    }
    return d * s;
}

float sd_segment(float x, float y, float ax, float ay, float bx, float by) {
    const float pax = x - ax, pay = y - ay, bax = bx - ax, bay = by - ay;
    const float l2 = bax * bax + bay * bay;
    const float h = l2 > 0 ? std::clamp((pax * bax + pay * bay) / l2, 0.0f, 1.0f) : 0.0f;
    const float dx = pax - bax * h, dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy);
}

// A teardrop: a disc of radius r with a point 1.9 r above its center.
float sd_drop(float x, float y, const Drop& d) {
    const float dx = x - d.x, dy = y - d.y;
    const float disc = std::sqrt(dx * dx + dy * dy) - d.r;
    // The point: an isosceles triangle from the tip down to the disc's center line.
    const float qx = 0.8f * d.r, qy = 1.9f * d.r;
    float px = std::fabs(dx), py = dy + 1.9f * d.r;  // tip at the origin, opening downward
    const float t = std::clamp((px * qx + py * qy) / (qx * qx + qy * qy), 0.0f, 1.0f);
    const float ax = px - qx * t, ay = py - qy * t;
    const float u = std::clamp(px / qx, 0.0f, 1.0f);
    const float bx = px - qx * u, by = py - qy;
    const float s = -1.0f;  // qy > 0
    const float d1 = std::min(ax * ax + ay * ay, bx * bx + by * by);
    const float d2 = std::min(s * (px * qy - py * qx), s * (py - qy));
    const float tri = -std::sqrt(d1) * (d2 < 0 ? -1.0f : 1.0f);
    return std::min(disc, tri);
}

struct Curve {
    float x[13], y[13];
    int n = 0;
};

Curve quad(float x0, float y0, float cx, float cy, float x1, float y1) {
    Curve c;
    c.n = 13;
    for (int i = 0; i < c.n; i++) {
        const float u = i / 12.0f, w = 1.0f - u;
        c.x[i] = w * w * x0 + 2 * w * u * cx + u * u * x1;
        c.y[i] = w * w * y0 + 2 * w * u * cy + u * u * y1;
    }
    return c;
}

Curve closed_curve(const Eye& e) {
    return quad(e.cx - e.w / 2 + 5, e.line_y0, e.cx, e.line_yc, e.cx + e.w / 2 - 5, e.line_y0);
}

Curve brow_line(const Eye& e) { return quad(e.bx0, e.by0, (e.bx0 + e.bx1) / 2, (e.by0 + e.by1) / 2, e.bx1, e.by1); }

px::Rect curve_box(const Curve& c, float pad) {
    float x1 = c.x[0], x2 = c.x[0], y1 = c.y[0], y2 = c.y[0];
    for (int i = 1; i < c.n; i++) {
        x1 = std::min(x1, c.x[i]);
        x2 = std::max(x2, c.x[i]);
        y1 = std::min(y1, c.y[i]);
        y2 = std::max(y2, c.y[i]);
    }
    return {static_cast<int>(std::floor(x1 - pad)), static_cast<int>(std::floor(y1 - pad)),
            static_cast<int>(std::ceil(x2 + pad)), static_cast<int>(std::ceil(y2 + pad))};
}

px::Rect unite(const px::Rect& a, const px::Rect& b) {
    if (a.x2 < a.x1) return b;
    if (b.x2 < b.x1) return a;
    return {std::min(a.x1, b.x1), std::min(a.y1, b.y1), std::max(a.x2, b.x2), std::max(a.y2, b.y2)};
}

px::Rect to_grid(const px::Rect& r) {
    auto down = [](int v) { return static_cast<int>(std::floor(v / static_cast<float>(kBlock))) * kBlock; };
    return {down(r.x1), down(r.y1), down(r.x2) + kBlock - 1, down(r.y2) + kBlock - 1};
}

px::Rect eye_box(const Eye& e) {
    return {static_cast<int>(std::floor(e.cx - e.w / 2 - 1)), static_cast<int>(std::floor(e.cy - e.h / 2 - 1)),
            static_cast<int>(std::ceil(e.cx + e.w / 2 + 1)), static_cast<int>(std::ceil(e.cy + e.h / 2 + 1))};
}

px::Rect drop_box(const Drop& d) {
    return {static_cast<int>(std::floor(d.x - d.r - 1)), static_cast<int>(std::floor(d.y - 1.9f * d.r - 1)),
            static_cast<int>(std::ceil(d.x + d.r + 1)), static_cast<int>(std::ceil(d.y + d.r + 1))};
}

px::Rect zed_box(const Zed& z) {
    return {static_cast<int>(std::floor(z.x - 3)), static_cast<int>(std::floor(z.y - z.size * 0.7f - 3)),
            static_cast<int>(std::ceil(z.x + z.size * 0.6f + 3)), static_cast<int>(std::ceil(z.y + 3))};
}

px::Rect blush_box(const Frame& f, int side) {
    const float x = kCenter + side * kBlushDx;
    return {static_cast<int>(std::floor(x - kBlushR - 1)), static_cast<int>(std::floor(f.blush_y - kBlushR - 1)),
            static_cast<int>(std::ceil(x + kBlushR + 1)), static_cast<int>(std::ceil(f.blush_y + kBlushR + 1))};
}

px::Rect clip(const px::Rect& a, const px::Rect& b) {
    return {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
}

// The visible eye: the rounded box below the upper lid and above the lower one. Built once
// per eye; called per pixel.
struct EyeShape {
    EyeShape(const Eye& eye, int side) : e(eye) {
        inner_x = e.cx - side * e.w / 2;
        const float slope = (e.lid_out - e.lid_in) / e.w;
        lid_dx = side * (e.lid_out - e.lid_in) / e.w;  // lid y per px of x
        inv_norm = 1.0f / std::sqrt(1.0f + slope * slope);
    }
    float operator()(float x, float y) const {
        const float box = sd_round_box(x - e.cx, y - e.cy, e.w / 2, e.h / 2, e.r);
        const float lid = (e.lid_in + (x - inner_x) * lid_dx - y) * inv_norm;
        return std::max({box, lid, y - e.low});
    }
    const Eye& e;
    float inner_x, lid_dx, inv_norm;
};

float sd_spiral(const Eye& e, float x, float y) {
    const float turns = 4.4f * kPi;
    const float b = (e.pr + 3.0f) / turns;
    const float dx = x - e.cx, dy = y - e.cy;
    const float r = std::sqrt(dx * dx + dy * dy);
    if (r > e.pr + 3.0f + kSpiralHalf + 1.0f) return 1e9f;  // past the outer turn: skip atan2
    float phi = std::atan2(dy, dx) - e.spin;
    phi = std::fmod(phi, 2 * kPi);
    if (phi < 0) phi += 2 * kPi;
    float d = 1e9f;
    for (int k = 0; k < 3; k++) {
        const float p = phi + 2 * kPi * k;
        if (p > turns) break;
        d = std::min(d, std::fabs(r - b * p));
    }
    return d;
}

float sd_pupil(const Frame& f, const Eye& e, float x, float y) {
    if (f.look == Look::Nozzle) return sd_hex(x - e.px, y - e.py, e.pr);
    return dist(x - e.px, y - e.py) - e.pr;
}

// Each pixel measures only the segments whose padded box it is in.
void stroke(px::Target& t, const Curve& c, float half, uint32_t rgb, int opa) {
    const px::Rect b = clip(curve_box(c, half + 1), t.clip);
    const float pad = half + 1.0f;
    for (int y = b.y1; y <= b.y2; y++) {
        const float yc = y + 0.5f;
        for (int x = b.x1; x <= b.x2; x++) {
            const float xc = x + 0.5f;
            float d = 1e9f;
            for (int i = 0; i + 1 < c.n; i++) {
                if (xc < std::min(c.x[i], c.x[i + 1]) - pad || xc > std::max(c.x[i], c.x[i + 1]) + pad ||
                    yc < std::min(c.y[i], c.y[i + 1]) - pad || yc > std::max(c.y[i], c.y[i + 1]) + pad)
                    continue;
                d = std::min(d, sd_segment(xc, yc, c.x[i], c.y[i], c.x[i + 1], c.y[i + 1]));
            }
            const float cv = cover(d - half);
            if (cv > 0) t.blend(x, y, rgb, alpha(cv) * opa / 255);
        }
    }
}

void block(px::Target& t, int bx, int by, uint32_t rgb) {
    for (int y = by; y < by + kBlock - 1; y++) t.span(y, bx, bx + kBlock - 2, rgb, 255);
}

// A curve as the blocks it passes through.
void block_curve(px::Target& t, const Curve& c, uint32_t rgb) {
    int last_x = -1000, last_y = -1000;
    for (int i = 0; i + 1 < c.n; i++)
        for (int k = 0; k < 4; k++) {
            const float u = k / 4.0f;
            const int bx = static_cast<int>(std::floor((c.x[i] + (c.x[i + 1] - c.x[i]) * u) / kBlock)) * kBlock;
            const int by = static_cast<int>(std::floor((c.y[i] + (c.y[i + 1] - c.y[i]) * u) / kBlock)) * kBlock;
            if (bx == last_x && by == last_y) continue;
            block(t, bx, by, rgb);
            last_x = bx;
            last_y = by;
        }
}

void draw_pixel_eye(px::Target& t, const Frame& f, const Eye& e, int side, const Colors& c) {
    const EyeShape shape(e, side);
    const px::Rect g = to_grid(eye_box(e));
    const int glint_x = static_cast<int>(std::floor((e.px - e.pr * 0.5f) / kBlock)) * kBlock;
    const int glint_y = static_cast<int>(std::floor((e.py - e.pr * 0.5f) / kBlock)) * kBlock;
    for (int by = g.y1; by <= g.y2; by += kBlock)
        for (int bx = g.x1; bx <= g.x2; bx += kBlock) {
            const float x = bx + kBlock / 2.0f, y = by + kBlock / 2.0f;
            if (shape(x, y) > 0) continue;
            if (f.pupil == Pupil::Heart) {
                block(t, bx, by, sd_heart(x - e.px, y - e.py, e.pr * 1.9f * e.heart) <= 0 ? c.heart : c.eye);
            } else if (f.pupil == Pupil::Normal && std::fabs(x - e.px) < e.pr * 0.8f && std::fabs(y - e.py) < e.pr * 0.8f) {
                if (bx == glint_x && by == glint_y) block(t, bx, by, c.glint);
            } else {
                block(t, bx, by, c.eye);
            }
        }
}

void draw_vector_eye(px::Target& t, const Frame& f, const Eye& e, int side, const Colors& c) {
    const EyeShape shape(e, side);
    const px::Rect b = clip(eye_box(e), t.clip);
    const float top = e.cy - e.h / 2;
    const float glint_r = f.look == Look::Classic ? 4.5f : 3.6f;
    const float gx = e.px - e.pr * 0.38f, gy = e.py - e.pr * 0.4f;
    for (int y = b.y1; y <= b.y2; y++) {
        const float yc = y + 0.5f;
        const bool stripe = f.look != Look::Layers || static_cast<int>(std::floor(yc - top)) % 7 < 5;
        for (int x = b.x1; x <= b.x2; x++) {
            const float xc = x + 0.5f;
            const float ce = cover(shape(xc, yc));
            if (ce <= 0) continue;
            if (f.look == Look::Classic) t.blend(x, y, c.sclera, alpha(ce));
            else if (stripe) t.blend(x, y, c.eye, alpha(ce));
            if (f.pupil == Pupil::Heart) {
                const float ch = std::min(ce, cover(sd_heart(xc - e.px, yc - e.py, e.pr * 1.9f * e.heart)));
                if (ch > 0) t.blend(x, y, c.heart, alpha(ch));
                continue;
            }
            if (f.pupil == Pupil::Spiral) {
                const float cs = std::min(ce, cover(sd_spiral(e, xc, yc) - kSpiralHalf));
                if (cs > 0) t.blend(x, y, f.look == Look::Classic ? c.eye : c.pupil, alpha(cs));
                continue;
            }
            if (far(xc, yc, e.px, e.py, e.pr)) continue;  // the pupil and its glint are inside this box
            if (f.look == Look::Classic) {
                const float ci = std::min(ce, cover(sd_pupil(f, e, xc, yc)));
                if (ci > 0) t.blend(x, y, c.eye, alpha(ci));
                const float cp = std::min(ce, cover(dist(xc - e.px, yc - e.py) - e.pr * 0.48f));
                if (cp > 0) t.blend(x, y, c.pupil, alpha(cp));
            } else {
                const float cp = std::min(ce, cover(sd_pupil(f, e, xc, yc)));
                if (cp > 0) t.blend(x, y, c.pupil, alpha(cp));
            }
            if (far(xc, yc, gx, gy, glint_r)) continue;
            const float cg = std::min(ce, cover(dist(xc - gx, yc - gy) - glint_r));
            if (cg > 0) t.blend(x, y, c.glint, alpha(cg) * 230 / 255);
        }
    }
}

void fill_drop(px::Target& t, const Drop& d, uint32_t rgb) {
    const px::Rect b = clip(drop_box(d), t.clip);
    for (int y = b.y1; y <= b.y2; y++)
        for (int x = b.x1; x <= b.x2; x++) {
            const float cv = cover(sd_drop(x + 0.5f, y + 0.5f, d));
            if (cv > 0) t.blend(x, y, rgb, alpha(cv));
        }
}

void draw_zed(px::Target& t, const Zed& z, uint32_t rgb) {
    if (z.opa <= 0) return;
    const float w = z.size * 0.6f, h = z.size * 0.7f;
    Curve c;
    const float xs[4] = {z.x, z.x + w, z.x, z.x + w}, ys[4] = {z.y - h, z.y - h, z.y, z.y};
    c.n = 4;
    for (int i = 0; i < 4; i++) {
        c.x[i] = xs[i];
        c.y[i] = ys[i];
    }
    stroke(t, c, std::max(1.0f, z.size * 0.07f), rgb, z.opa);
}

}  // namespace

Colors colors_for(const Palette& p) {
    return {mix_rgb(p.primary, 0xFFFFFF, 0.25f), mix_rgb(p.screen_bg, 0x000000, 0.45f), p.text, 0xFFFFFF,
            mix_rgb(p.danger, 0xFFFFFF, 0.2f), p.danger, mix_rgb(p.info, 0xFFFFFF, 0.45f)};
}

void regions(const Frame& f, px::Rect out[kRegionCount]) {
    const px::Rect none{0, 0, -1, -1};
    const px::Rect screen{0, 0, 239, 239};
    for (int i = 0; i < kRegionCount; i++) out[i] = none;
    for (int i = 0; i < 2; i++) {
        const Eye& e = f.eye[i];
        px::Rect r = e.closed != Closed::No ? curve_box(closed_curve(e), kLineHalf + 1) : eye_box(e);
        if (e.brow) r = unite(r, curve_box(brow_line(e), kBrowHalf + 1));
        out[i] = clip(f.look == Look::Pixel ? to_grid(r) : r, screen);
    }
    if (f.blush) {
        out[2] = clip(blush_box(f, -1), screen);
        out[3] = clip(blush_box(f, 1), screen);
    }
    if (f.tear.r > 0) out[4] = clip(drop_box(f.tear), screen);
    if (f.sweat.r > 0) out[5] = clip(drop_box(f.sweat), screen);
    for (int i = 0; i < 3; i++)
        if (f.z[i].opa > 0) out[6 + i] = clip(zed_box(f.z[i]), screen);
}

namespace {

constexpr float kTol = 0.05f;  // px
bool near(float x, float y) { return std::fabs(x - y) < kTol; }

bool same_eye(const Frame& a, const Frame& b, int i) {
    const Eye &p = a.eye[i], &q = b.eye[i];
    if (a.look != b.look || a.pupil != b.pupil || p.closed != q.closed || p.brow != q.brow) return false;
    const float fp[] = {p.cx, p.cy, p.w, p.h, p.r, p.lid_in, p.lid_out, p.low, p.px, p.py, p.pr,
                        p.line_y0, p.line_yc, p.bx0, p.by0, p.bx1, p.by1};
    const float fq[] = {q.cx, q.cy, q.w, q.h, q.r, q.lid_in, q.lid_out, q.low, q.px, q.py, q.pr,
                        q.line_y0, q.line_yc, q.bx0, q.by0, q.bx1, q.by1};
    for (size_t k = 0; k < sizeof fp / sizeof fp[0]; k++)
        if (!near(fp[k], fq[k])) return false;
    // In pixels at the pupil's edge.
    if (a.pupil == Pupil::Spiral && !near(p.spin * (p.pr + 3), q.spin * (q.pr + 3))) return false;
    if (a.pupil == Pupil::Heart && !near(p.heart * p.pr * 1.9f, q.heart * q.pr * 1.9f)) return false;
    return true;
}

bool same_drop(const Drop& a, const Drop& b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.r, b.r); }

}  // namespace

int advance(Frame& a, const Frame& b, px::Rect out[2 * kRegionCount]) {
    px::Rect ra[kRegionCount], rb[kRegionCount];
    regions(a, ra);
    regions(b, rb);
    const bool same[kRegionCount] = {
        same_eye(a, b, 0),
        same_eye(a, b, 1),
        a.blush == b.blush && near(a.blush_y, b.blush_y),
        a.blush == b.blush && near(a.blush_y, b.blush_y),
        same_drop(a.tear, b.tear),
        same_drop(a.sweat, b.sweat),
        near(a.z[0].x, b.z[0].x) && near(a.z[0].y, b.z[0].y) && a.z[0].opa == b.z[0].opa,
        near(a.z[1].x, b.z[1].x) && near(a.z[1].y, b.z[1].y) && a.z[1].opa == b.z[1].opa,
        near(a.z[2].x, b.z[2].x) && near(a.z[2].y, b.z[2].y) && a.z[2].opa == b.z[2].opa,
    };
    int n = 0;
    for (int i = 0; i < kRegionCount; i++) {
        if (same[i]) continue;
        if (ra[i].x2 >= ra[i].x1) out[n++] = ra[i];
        if (rb[i].x2 >= rb[i].x1) out[n++] = rb[i];
    }
    // The look and the pupil's kind belong to both eyes; when they differ both eyes changed.
    if (!same[0] || !same[1]) {
        a.look = b.look;
        a.pupil = b.pupil;
    }
    for (int i = 0; i < 2; i++)
        if (!same[i]) a.eye[i] = b.eye[i];
    if (!same[2]) {
        a.blush = b.blush;
        a.blush_y = b.blush_y;
    }
    if (!same[4]) a.tear = b.tear;
    if (!same[5]) a.sweat = b.sweat;
    for (int i = 0; i < 3; i++)
        if (!same[6 + i]) a.z[i] = b.z[i];
    a.big_clock = b.big_clock;
    return n;
}

void draw(px::Target& t, const Frame& f, const Colors& c) {
    const bool pixel = f.look == Look::Pixel;
    for (int i = 0; i < 2; i++) {
        const Eye& e = f.eye[i];
        const int side = i == 0 ? -1 : 1;
        if (e.closed != Closed::No) {
            if (pixel) block_curve(t, closed_curve(e), c.eye);
            else stroke(t, closed_curve(e), kLineHalf, c.eye, 255);
        } else if (pixel) {
            draw_pixel_eye(t, f, e, side, c);
            if (f.pupil == Pupil::Spiral) {
                const EyeShape shape(e, side);
                const px::Rect b = clip(eye_box(e), t.clip);
                for (int y = b.y1; y <= b.y2; y++)
                    for (int x = b.x1; x <= b.x2; x++) {
                        const float cs = std::min(cover(shape(x + 0.5f, y + 0.5f)),
                                                  cover(sd_spiral(e, x + 0.5f, y + 0.5f) - kSpiralHalf));
                        if (cs > 0) t.blend(x, y, c.pupil, alpha(cs));
                    }
            }
        } else {
            draw_vector_eye(t, f, e, side, c);
        }
        if (e.brow) {
            if (pixel) block_curve(t, brow_line(e), c.eye);
            else stroke(t, brow_line(e), kBrowHalf, c.eye, 255);
        }
    }
    if (f.blush) {
        px::disc(t, kCenter - kBlushDx, f.blush_y, kBlushR, c.blush, 100);
        px::disc(t, kCenter + kBlushDx, f.blush_y, kBlushR, c.blush, 100);
    }
    if (f.tear.r > 0) fill_drop(t, f.tear, c.tear);
    if (f.sweat.r > 0) fill_drop(t, f.sweat, c.tear);
    for (const Zed& z : f.z) draw_zed(t, z, c.eye);
}

}  // namespace knomi::eyes
