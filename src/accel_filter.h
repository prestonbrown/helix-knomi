// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turns raw accelerometer readings (gravity included, in g) into the toolhead acceleration a
// face animates with: a mount tilt reads about 0 at rest, noise is smoothed, and the result
// is clamped. Pure arithmetic, no hardware or LVGL.
#pragma once

namespace knomi {

struct AccelFilterConfig {
    // Gravity tracking. A slow baseline follows the raw reading and is subtracted, so a
    // tilted mount settles to 0. A toolhead move is shorter than this, so it passes through.
    float baseline_tau_s = 1.5f;
    // While the reading is further than baseline_gate_g from the baseline (a move, or a
    // fresh tilt) the baseline adapts baseline_slow_factor times slower: a move is not
    // absorbed into gravity, and a re-tilted mount still converges.
    float baseline_gate_g = 0.12f;
    float baseline_slow_factor = 8.0f;
    // One-pole low-pass on the baseline-free signal, for display.
    float smooth_tau_s = 0.05f;
    // Magnitudes below this read 0; larger ones are reduced by it, so there is no jump.
    float deadband_g = 0.01f;
    // Output limit, symmetric.
    float clamp_g = 1.0f;
};

// One axis. Call update() at each sample with the time since the previous one.
class AxisFilter {
public:
    explicit AxisFilter(const AccelFilterConfig& cfg = {}) : cfg_(cfg) {}
    void reset() { primed_ = false; }
    float update(float raw_g, float dt_s);
    float baseline() const { return baseline_; }

private:
    AccelFilterConfig cfg_;
    bool primed_ = false;
    float baseline_ = 0.0f;
    float smooth_ = 0.0f;
};

// Which raw sensor axis (0 = X, 1 = Y, 2 = Z) feeds each of the face's two axes, and the
// sign. Depends on how the board sits on the toolhead.
struct AxisMap {
    int axis_x = 0;
    float sign_x = 1.0f;
    int axis_y = 1;
    float sign_y = 1.0f;
};

struct Accel2 {
    float x = 0.0f;
    float y = 0.0f;
};

// Applies the mapping to a raw {x, y, z} triple. An out-of-range axis index reads 0.
Accel2 map_axes(const float raw[3], const AxisMap& map);

// Both face axes: map, then filter each.
class AccelFilter {
public:
    explicit AccelFilter(const AccelFilterConfig& cfg = {}) : x_(cfg), y_(cfg) {}
    void reset() { x_.reset(); y_.reset(); }
    Accel2 update(const float raw_g[3], const AxisMap& map, float dt_s);

private:
    AxisFilter x_, y_;
};

}  // namespace knomi
