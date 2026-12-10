// SPDX-License-Identifier: GPL-3.0-or-later
//
// LIS2DW12 accelerometer: probe, configure for 100 Hz, and a sampling task that publishes
// the latest reading. Absence of the chip is not an error for the rest of the firmware.
#pragma once

#include <cstdint>

#include "accel_filter.h"
#include "sensor_codec.h"

namespace knomi::hw {

struct AccelReading {
    float raw_g[3] = {};        // sensor X, Y, Z in g, gravity included
    float horizontal_g = 0.0f;  // mapped and filtered, what FaceModel::accel_x holds
    float vertical_g = 0.0f;    // mapped and filtered, ay
    int64_t t_us = 0;           // esp_timer time of the sample
    uint32_t seq = 0;           // increments per sample
};

// Probes WHO_AM_I at 0x19 then 0x18 (expect 0x44), configures 100 Hz, and starts the
// sampling task. Returns false (after logging why) if no sensor answers. Safe to call once.
bool lis2dw12_start(AccelRange range = AccelRange::G2);

bool lis2dw12_running();

// Copies the latest sample. False until the first sample arrives.
bool lis2dw12_latest(AccelReading* out);

// The extremes of every sample since the previous call, which then starts a new window:
// a move's acceleration lasts tens of milliseconds, far shorter than any polling interval.
struct AccelPeaks {
    float raw_min[3] = {9, 9, 9}, raw_max[3] = {-9, -9, -9};
    float h_min = 9, h_max = -9, v_min = 9, v_max = -9;
    uint32_t samples = 0;
};
AccelPeaks lis2dw12_take_peaks();

// Which raw axes the face sees as its horizontal and vertical, and their signs. Takes
// effect on the next sample.
void lis2dw12_set_mapping(const AxisMap& map);

}  // namespace knomi::hw
