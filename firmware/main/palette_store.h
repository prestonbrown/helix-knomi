// SPDX-License-Identifier: GPL-3.0-or-later
//
// The last HelixScreen palette received, kept in NVS so the faces and the web pages have
// HelixScreen's colors from boot, before Moonraker answers. Thread-safe (NVS is).
#pragma once

#include <optional>

#include "palette.h"

namespace knomi::hw {

std::optional<Palette> load_palette();
void save_palette(const std::optional<Palette>& p);  // nullopt erases it

}  // namespace knomi::hw
