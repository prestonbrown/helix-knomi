// SPDX-License-Identifier: GPL-3.0-or-later
#include "web_theme.h"

#include <cstdio>

namespace knomi {

namespace {

void var(std::string* css, const char* name, uint32_t c) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "--%s:#%06lx;", name, static_cast<unsigned long>(c & 0xFFFFFF));
    *css += buf;
}

}  // namespace

std::string web_theme_css(const std::optional<Palette>& helix) {
    const Palette p = helix ? *helix : Palette();  // the default Palette is HelixScreen's default theme
    const uint32_t bg = p.screen_bg, fg = p.text, accent = p.primary, danger = p.danger;
    std::string css = ":root{";
    var(&css, "bg", bg);
    var(&css, "fg", fg);
    var(&css, "accent", accent);
    var(&css, "accent-ink", ink_on(accent));
    var(&css, "err", danger);
    var(&css, "top", mix_rgb(bg, fg, 0.03f));
    var(&css, "card", mix_rgb(bg, fg, 0.05f));
    var(&css, "field", mix_rgb(bg, fg, 0.09f));
    var(&css, "alt", mix_rgb(bg, fg, 0.14f));
    var(&css, "line", mix_rgb(bg, fg, 0.16f));
    var(&css, "muted", mix_rgb(fg, bg, 0.32f));
    var(&css, "sel", mix_rgb(bg, accent, 0.2f));
    css += "}";
    return css;
}

}  // namespace knomi
