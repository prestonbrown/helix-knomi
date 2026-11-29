// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstring>
#include <string>

#include "check.h"
#include "json_guard.h"

using namespace knomi;

TEST("normal messages pass the depth guard") {
    const char* m = "{\"result\":{\"status\":{\"print_stats\":{\"info\":{\"current_layer\":3}}}}}";
    CHECK(json_depth_ok(m, std::strlen(m)));
}

TEST("deep nesting is refused, brackets inside strings are not counted") {
    const std::string deep(kMaxJsonDepth + 1, '[');
    CHECK(!json_depth_ok(deep.c_str(), deep.size()));
    const std::string ok(kMaxJsonDepth, '[');
    CHECK(json_depth_ok(ok.c_str(), ok.size()));
    const std::string in_string = "{\"msg\":\"" + std::string(200, '[') + "\\\"" + std::string(200, '{') + "\"}";
    CHECK(json_depth_ok(in_string.c_str(), in_string.size()));
}
