// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings in NVS namespace "knomi": mr_host, mr_port, face, colors, bright, saver,
// done_hold, tz. The WiFi keys ssid and pass live in the same namespace and are not touched.
#pragma once

#include "settings.h"

namespace knomi::hw {

// Reads what is stored; a missing or invalid key keeps its default. Never fails.
Settings settings_load();

// Validates a copy and writes it; returns false (and stores nothing) if it is invalid or
// NVS fails.
bool settings_save(const Settings& s);

// The settings loaded at boot, then whatever settings_save last stored. Thread-safe.
Settings settings_current();

}  // namespace knomi::hw
