// SPDX-License-Identifier: GPL-3.0-or-later
//
// cJSON parses nesting recursively, 1000 levels deep by default, which overflows the small
// task stacks this firmware runs it on. Every parse of outside input checks depth first.
#pragma once

#include <cstddef>

namespace knomi {

// Deepest object/array nesting any message this firmware reads needs, with margin.
constexpr int kMaxJsonDepth = 24;

// True when no object or array in `text` nests deeper than max_depth. Brackets inside
// strings (including escaped quotes) do not count.
bool json_depth_ok(const char* text, size_t len, int max_depth = kMaxJsonDepth);

}  // namespace knomi
