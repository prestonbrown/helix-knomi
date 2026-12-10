// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings_store.h"

#include <mutex>

#include "esp_log.h"
#include "nvs.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "settings";
constexpr const char* kNvsNs = "knomi";

std::mutex g_mu;
Settings g_current;
bool g_loaded = false;

bool get_str(nvs_handle_t h, const char* key, std::string* out) {
    size_t n = 0;
    if (nvs_get_str(h, key, nullptr, &n) != ESP_OK || n == 0) return false;
    std::string v(n, '\0');
    if (nvs_get_str(h, key, &v[0], &n) != ESP_OK) return false;
    v.resize(n ? n - 1 : 0);  // drop the terminator
    *out = v;
    return true;
}

}  // namespace

Settings settings_load() {
    Settings s;
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READONLY, &h) == ESP_OK) {
        get_str(h, "mr_host", &s.mr_host);
        nvs_get_u16(h, "mr_port", &s.mr_port);
        get_str(h, "face", &s.face);
        get_str(h, "colors", &s.colors);
        nvs_get_u8(h, "bright", &s.brightness);
        get_str(h, "saver", &s.saver);
        get_str(h, "eyes_look", &s.eyes_look);
        nvs_get_u16(h, "done_hold", &s.done_hold_min);
        get_str(h, "tz", &s.tz);
        get_str(h, "channel", &s.channel);
        nvs_close(h);
    }
    const std::string bad = validate(s);
    if (!bad.empty()) {
        ESP_LOGW(kTag, "stored settings invalid (%s); using defaults", bad.c_str());
        s = Settings();
    }
    std::lock_guard<std::mutex> l(g_mu);
    g_current = s;
    g_loaded = true;
    return s;
}

bool settings_save(const Settings& in) {
    Settings s = in;
    if (!validate(s).empty()) return false;
    nvs_handle_t h;
    if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return false;
    const bool ok = nvs_set_str(h, "mr_host", s.mr_host.c_str()) == ESP_OK &&
                    nvs_set_u16(h, "mr_port", s.mr_port) == ESP_OK &&
                    nvs_set_str(h, "face", s.face.c_str()) == ESP_OK &&
                    nvs_set_str(h, "colors", s.colors.c_str()) == ESP_OK &&
                    nvs_set_u8(h, "bright", s.brightness) == ESP_OK &&
                    nvs_set_str(h, "saver", s.saver.c_str()) == ESP_OK &&
                    nvs_set_str(h, "eyes_look", s.eyes_look.c_str()) == ESP_OK &&
                    nvs_set_u16(h, "done_hold", s.done_hold_min) == ESP_OK &&
                    nvs_set_str(h, "tz", s.tz.c_str()) == ESP_OK &&
                    nvs_set_str(h, "channel", s.channel.c_str()) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok) {
        ESP_LOGE(kTag, "saving settings failed");
        return false;
    }
    std::lock_guard<std::mutex> l(g_mu);
    g_current = s;
    g_loaded = true;
    return true;
}

std::mutex g_update_mu;

bool settings_update(const std::function<bool(Settings&)>& change) {
    std::lock_guard<std::mutex> l(g_update_mu);
    Settings s = settings_current();
    if (!change(s)) return false;
    return settings_save(s);
}

Settings settings_current() {
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (g_loaded) return g_current;
    }
    return settings_load();
}

}  // namespace knomi::hw
