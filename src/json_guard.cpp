// SPDX-License-Identifier: GPL-3.0-or-later
#include "json_guard.h"

namespace knomi {

bool json_depth_ok(const char* text, size_t len, int max_depth) {
    if (!text) return true;
    int depth = 0;
    bool in_string = false, escaped = false;
    for (size_t i = 0; i < len && text[i]; i++) {
        const char c = text[i];
        if (in_string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
            continue;
        }
        if (c == '"') in_string = true;
        else if (c == '{' || c == '[') {
            if (++depth > max_depth) return false;
        } else if (c == '}' || c == ']') {
            if (depth > 0) depth--;
        }
    }
    return true;
}

}  // namespace knomi
