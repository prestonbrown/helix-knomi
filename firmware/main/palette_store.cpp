// SPDX-License-Identifier: GPL-3.0-or-later
#include "palette_store.h"

#include "nvs.h"

namespace knomi::hw {

namespace {
constexpr const char* kNvsNs = "knomi";
constexpr const char* kPaletteKey = "pal";
}  // namespace

std::optional<Palette> load_palette() {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READONLY, &h) != ESP_OK) return std::nullopt;
    Palette p;
    size_t n = sizeof p;
    const bool ok = nvs_get_blob(h, kPaletteKey, &p, &n) == ESP_OK && n == sizeof p;
    nvs_close(h);
    return ok ? std::optional<Palette>(p) : std::nullopt;
}

void save_palette(const std::optional<Palette>& p) {
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return;
    if (p) nvs_set_blob(h, kPaletteKey, &*p, sizeof *p);
    else nvs_erase_key(h, kPaletteKey);
    nvs_commit(h);
    nvs_close(h);
}

}  // namespace knomi::hw
