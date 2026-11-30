// SPDX-License-Identifier: GPL-3.0-or-later
#include <string>

#include "check.h"
#include "web_theme.h"

using namespace knomi;

namespace {
bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
}  // namespace

TEST("with no HelixScreen theme the pages take HelixScreen's default look") {
    const std::string css = web_theme_css(std::nullopt);
    CHECK(has(css, "--bg:#19191c"));
    CHECK(has(css, "--accent:#3a7cc8"));
    CHECK(has(css, "--fg:#e8e8ec"));
    CHECK(has(css, "--accent-ink:#ffffff"));  // white reads best on that blue
}

TEST("a published theme's background, text and primary drive the page") {
    Palette p;
    p.screen_bg = 0x101418;
    p.text = 0xECEFF4;
    p.primary = 0xFF6A00;
    p.danger = 0xE74C3C;
    const std::string css = web_theme_css(p);
    CHECK(has(css, "--bg:#101418"));
    CHECK(has(css, "--fg:#eceff4"));
    CHECK(has(css, "--accent:#ff6a00"));
    CHECK(has(css, "--err:#e74c3c"));
}

TEST("button text is dark on a light primary and light on a dark one") {
    Palette p;
    p.screen_bg = 0x19191C;
    p.text = 0xE8E8EC;
    p.primary = 0xF5D76E;  // pale yellow
    CHECK(has(web_theme_css(p), "--accent-ink:#111113"));
    p.primary = 0x1B3A5C;  // navy
    CHECK(has(web_theme_css(p), "--accent-ink:#ffffff"));
}

TEST("cards, fields and borders step from the background toward the text") {
    Palette p;
    p.screen_bg = 0x000000;
    p.text = 0xFFFFFF;
    const std::string css = web_theme_css(p);
    CHECK(has(css, "--card:#0d0d0d"));   // 5%
    CHECK(has(css, "--field:#171717"));  // 9%
    CHECK(has(css, "--line:#292929"));   // 16%
}

TEST("the built-in palette is HelixScreen's default theme") {
    const Palette p;
    CHECK(p.primary == 0x3A7CC8);
    CHECK(p.screen_bg == 0x19191C);
    CHECK(p.text == 0xE8E8EC);
    CHECK(web_theme_css(p) == web_theme_css(std::nullopt));
}

TEST("ink_on picks dark text on light colors and white on dark ones") {
    CHECK(ink_on(0xF5D76E) == 0x111113);
    CHECK(ink_on(0x3A7CC8) == 0xFFFFFF);
}
