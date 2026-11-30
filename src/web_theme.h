// SPDX-License-Identifier: GPL-3.0-or-later
//
// Colors for the unit's web pages, as a CSS ":root" block. They come from HelixScreen's
// active theme when one has been published (the same record the faces use), else from
// HelixScreen's default dark theme, so the pages look like HelixScreen either way.
#pragma once

#include <optional>
#include <string>

#include "palette.h"

namespace knomi {

std::string web_theme_css(const std::optional<Palette>& helix);

}  // namespace knomi
