// SPDX-License-Identifier: GPL-3.0-or-later
#include "web_theme.h"

#include <cstdio>

namespace knomi {

namespace {

// HelixScreen's default dark theme (config/themes/helixscreen.json in HelixScreen).
constexpr uint32_t kDefaultBg = 0x19191C;
constexpr uint32_t kDefaultText = 0xE8E8EC;
constexpr uint32_t kDefaultPrimary = 0x3A7CC8;
constexpr uint32_t kDefaultDanger = 0xD94848;

uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        const float ca = static_cast<float>((a >> shift) & 0xFF), cb = static_cast<float>((b >> shift) & 0xFF);
        out |= static_cast<uint32_t>(ca + (cb - ca) * t + 0.5f) << shift;
    }
    return out;
}

float luminance(uint32_t c) {
    return (0.2126f * ((c >> 16) & 0xFF) + 0.7152f * ((c >> 8) & 0xFF) + 0.0722f * (c & 0xFF)) / 255.0f;
}

void var(std::string* css, const char* name, uint32_t c) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "--%s:#%06lx;", name, static_cast<unsigned long>(c & 0xFFFFFF));
    *css += buf;
}

}  // namespace

std::string web_theme_css(const std::optional<Palette>& helix) {
    const uint32_t bg = helix ? helix->screen_bg : kDefaultBg;
    const uint32_t fg = helix ? helix->text : kDefaultText;
    const uint32_t accent = helix ? helix->primary : kDefaultPrimary;
    const uint32_t danger = helix ? helix->danger : kDefaultDanger;
    std::string css = ":root{";
    var(&css, "bg", bg);
    var(&css, "fg", fg);
    var(&css, "accent", accent);
    var(&css, "accent-ink", luminance(accent) > 0.55f ? 0x111113 : 0xFFFFFF);
    var(&css, "err", danger);
    var(&css, "top", mix(bg, fg, 0.03f));
    var(&css, "card", mix(bg, fg, 0.05f));
    var(&css, "field", mix(bg, fg, 0.09f));
    var(&css, "alt", mix(bg, fg, 0.14f));
    var(&css, "line", mix(bg, fg, 0.16f));
    var(&css, "muted", mix(fg, bg, 0.32f));
    var(&css, "sel", mix(bg, accent, 0.2f));
    css += "}";
    return css;
}

}  // namespace knomi
