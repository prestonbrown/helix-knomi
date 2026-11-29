// SPDX-License-Identifier: GPL-3.0-or-later
#include "accel_filter.h"

#include <cmath>

namespace knomi {

namespace {

// Smoothing factor of a one-pole filter with time constant tau over a step of dt.
float alpha(float dt_s, float tau_s) {
    if (tau_s <= 0.0f) return 1.0f;
    if (dt_s <= 0.0f) return 0.0f;
    return 1.0f - std::exp(-dt_s / tau_s);
}

}  // namespace

float AxisFilter::update(float raw_g, float dt_s) {
    if (!primed_) {
        primed_ = true;
        baseline_ = raw_g;
        smooth_ = 0.0f;
        return 0.0f;
    }
    const float residual = raw_g - baseline_;
    const bool moving = std::fabs(residual) > cfg_.baseline_gate_g;
    const float tau = moving ? cfg_.baseline_tau_s * cfg_.baseline_slow_factor : cfg_.baseline_tau_s;
    baseline_ += alpha(dt_s, tau) * residual;
    smooth_ += alpha(dt_s, cfg_.smooth_tau_s) * (residual - smooth_);

    float out = smooth_;
    const float mag = std::fabs(out) - cfg_.deadband_g;
    out = mag > 0.0f ? std::copysign(mag, out) : 0.0f;
    if (out > cfg_.clamp_g) out = cfg_.clamp_g;
    if (out < -cfg_.clamp_g) out = -cfg_.clamp_g;
    return out;
}

Accel2 map_axes(const float raw[3], const AxisMap& map) {
    auto pick = [&](int axis, float sign) {
        return (axis >= 0 && axis < 3) ? raw[axis] * sign : 0.0f;
    };
    return {pick(map.axis_x, map.sign_x), pick(map.axis_y, map.sign_y)};
}

Accel2 AccelFilter::update(const float raw_g[3], const AxisMap& map, float dt_s) {
    const Accel2 m = map_axes(raw_g, map);
    return {x_.update(m.x, dt_s), y_.update(m.y, dt_s)};
}

}  // namespace knomi
